"""Cozo adapter for the plugin and web-clipper knowledge protocol."""

from __future__ import annotations

import os
import unittest
from pathlib import Path
from unittest.mock import patch

from src.agents.clipper.extract import ClipRequest
from src.agents.clipper.file import file_clip
from src.agents.plugins.cozo_store import CozoKnowledgeStore, knowledge_worker_available
from src.agents.plugins.knowledge import FileVault, current_store, set_store
from src.agents.plugins.paper import PaperDraft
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


class FallbackTest(TempHome):
    def tearDown(self) -> None:
        set_store(None)
        super().tearDown()

    def test_current_store_falls_back_when_the_worker_cannot_run(self) -> None:
        set_store(None)
        with patch("src.agents.plugins.cozo_store.knowledge_worker_available", return_value=False):
            chosen = current_store()
        self.assertIsInstance(chosen, FileVault)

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


@unittest.skipUnless(WORKER_READY, "knowledge worker cannot run (pycozo missing)")
class CozoStoreTest(TempHome):
    def setUp(self) -> None:
        super().setUp()
        set_store(None)
        self.db = str(self.home / "knowledge" / "throwaway.db")
        self.store = CozoKnowledgeStore(db=self.db, vault=self.home / "vault")

    def tearDown(self) -> None:
        set_store(None)
        super().tearDown()

    def test_paper_note_and_web_clip_round_trip_through_the_native_store(self) -> None:
        paper = self.store.create_paper_note(
            PaperDraft(
                title="Attention Is All You Need",
                citation="Vaswani, A. et al. (2017)",
                abstract="The dominant sequence transduction models.",
                source_url="https://arxiv.org/abs/1706.03762",
            )
        )
        self.assertEqual(paper["supertags"], ["Paper"])
        self.assertEqual(paper["citation"], "Vaswani, A. et al. (2017)")
        self.assertIn("The dominant sequence transduction models.", paper["body"])
        native = store.get_note(paper["id"], db=self.db)
        self.assertEqual(native["id"], paper["id"])
        self.assertIn("Paper", native["supertags"])

        incoming = ClipRequest(
            url="https://example.com/article",
            title="Hello",
            html=(
                "<article><h1>Hello</h1><p>Body text that is long enough to be the "
                "article region for the reader.</p></article>"
            ),
            truncated=False,
            captured_at="2026-12-05",
        )
        filed = file_clip(incoming, self.store)
        self.assertTrue(filed.path.startswith("clips/"))
        clip = self.store.get_node(filed.id)
        self.assertEqual(clip["supertags"], ["WebClip"])
        self.assertEqual(clip["web_clip"]["source_url"], "https://example.com/article")
        self.assertEqual(clip["web_clip"]["captured_at"], "2026-12-05")
        native_clip = store.get_note(filed.id, db=self.db)
        self.assertEqual(native_clip["path"], filed.path)
        self.assertIn("WebClip", native_clip["supertags"])

    def test_search_edge_datalog_and_data_file(self) -> None:
        first = self.store.create_paper_note(PaperDraft(title="Sparse gradients", abstract="Adam"))
        second = self.store.create_paper_note(PaperDraft(title="RMSProp notes", abstract="Fixes"))
        hits = self.store.search_nodes("Sparse")
        self.assertTrue(any(row["id"] == first["id"] for row in hits))
        linked = self.store.create_edge(first["id"], second["id"], "related")
        self.assertIn(second["id"], linked["related"])
        result = self.store.query_datalog(
            "?[id, title] := *node{id, title @ 'NOW'}, title = $t",
            {"t": "Sparse gradients"},
        )
        self.assertTrue(result.get("rows"))
        self.store.attach_data_file(first["id"], "loss.csv", "step,loss\n1,0.5\n", "csv")
        text = self.store.read_data_file(first["id"], f"data/{first['id']}/loss.csv")
        self.assertEqual(text, "step,loss\n1,0.5\n")

    def test_missing_note_is_404(self) -> None:
        with self.assertRaises(JobError) as caught:
            self.store.get_node("00000000-0000-4000-8000-000000000000")
        self.assertEqual(caught.exception.status, 404)

    def test_current_store_uses_cozo_when_the_worker_is_available(self) -> None:
        set_store(None)
        chosen = current_store()
        self.assertIsInstance(chosen, CozoKnowledgeStore)
        note = chosen.create_paper_note(PaperDraft(title="Default path paper"))
        loaded = store.get_note(note["id"])
        self.assertEqual(loaded["title"], "Default path paper")
