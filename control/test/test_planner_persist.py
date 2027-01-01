"""Planner open_store persistence through the native knowledge store."""

from __future__ import annotations

import os
import unittest
from pathlib import Path
from unittest.mock import patch
from uuid import UUID

from src.agents.planner import calendar as cal
from src.agents.planner import items
from src.agents.planner.calendar import Schedule
from src.agents.planner.store import KnowledgeStore, open_store, reset_stores
from src.knowledge import planner_persist
from src.knowledge import store as native

from support import TempHome

HOUR = 3_600.0
MONDAY = 1_772_409_600.0  # 2026-03-02 00:00 UTC


def _worker_python() -> str | None:
    explicit = os.environ.get("CA_WORKER_PYTHON", "").strip()
    if explicit:
        return explicit
    aa_root = Path(__file__).resolve().parents[2]
    local = aa_root / ".venv" / "bin" / "python"
    if local.is_file():
        return str(local)
    return None


class PlannerPersistTest(TempHome):
    def setUp(self) -> None:
        super().setUp()
        reset_stores()
        worker = _worker_python()
        if worker and not os.environ.get("CA_WORKER_PYTHON"):
            patcher = patch.dict(os.environ, {"CA_WORKER_PYTHON": worker})
            patcher.start()
            self.addCleanup(patcher.stop)
        self.native = planner_persist.available()

    def tearDown(self) -> None:
        reset_stores()
        super().tearDown()

    def test_knowledge_store_stays_the_in_memory_double(self) -> None:
        store = KnowledgeStore()
        item = items.create(store, "task", "Local", None, 0, 1.0)
        reset_stores()
        self.assertEqual(store.live_node(UUID(item["id"])).title, "Local")
        self.assertIsInstance(KnowledgeStore(), KnowledgeStore)

    def test_open_store_without_worker_stays_process_local(self) -> None:
        if self.native:
            self.skipTest("knowledge worker is available")
        store = open_store()
        created = items.create(store, "task", "Memory", None, 0, 1.0)
        reset_stores()
        again = open_store()
        self.assertEqual(items.list_items(again), [])
        self.assertNotEqual(created["id"], "")

    def test_planner_rows_survive_reset_when_worker_is_available(self) -> None:
        if not self.native:
            self.skipTest("knowledge worker is not available")
        store = open_store()
        project = items.create(store, "project", "Thesis", None, 2, 1.0)
        task = items.create(store, "task", "Write intro", UUID(project["id"]), 0, 1.0)
        items.set_schedule(store, UUID(task["id"]), Schedule(due_at=100.0, tz="Europe/Lisbon"))
        items.change_status(store, UUID(task["id"]), "in_progress", 2.0)
        note_id = store.create_note("Lemma", 1.0)
        items.link_note(store, UUID(task["id"]), note_id, 3.0)
        reset_stores()
        again = open_store()
        loaded = items.get(again, UUID(task["id"]))
        self.assertEqual(loaded["title"], "Write intro")
        self.assertEqual(loaded["status"], "in_progress")
        self.assertEqual(loaded["parent"], project["id"])
        self.assertEqual(loaded["schedule"]["due_at"], 100.0)
        self.assertEqual(items.linked_notes(again, UUID(task["id"])), [note_id])
        titles = {row["title"] for row in native.list_notes(node_type=None)}
        self.assertIn("Write intro", titles)
        self.assertIn("Thesis", titles)
        self.assertIn("Lemma", titles)

    def test_calendar_and_review_rows_survive_reset(self) -> None:
        if not self.native:
            self.skipTest("knowledge worker is not available")
        from src.agents.review import cards

        store = open_store()
        event = cal.create_event(
            store, "Seminar", Schedule(starts_at=MONDAY + 9 * HOUR, ends_at=MONDAY + 10 * HOUR), 1.0
        )
        series = cal.set_recurrence(store, event, "FREQ=WEEKLY;BYDAY=MO", "schedule")
        note_id = store.create_note("Attention", 1.0)
        card = cards.create_card(store, note_id, 1.0, front="What is attention?", back="Focus.")
        reset_stores()
        again = open_store()
        window = cal.window(again, MONDAY, MONDAY + 8 * 86_400.0)
        self.assertEqual([row["title"] for row in window], ["Seminar", "Seminar"])
        self.assertEqual(window[0]["recurrence_id"], str(series))
        loaded = cards.get_card(again, UUID(card["id"]))
        self.assertEqual(loaded["front"], "What is attention?")
        self.assertEqual(loaded["note_id"], str(note_id))
        native_cards = native.list_cards(note_id=str(note_id))
        self.assertEqual(len(native_cards), 1)
        self.assertEqual(native_cards[0]["id"], card["id"])


if __name__ == "__main__":
    unittest.main()
