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
from src.agents.review.fsrs import Rating
from src.knowledge import planner_persist
from src.knowledge import store as native
from src.shared.errors import JobError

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


def _ids(rows: list[dict], key: str) -> set[str]:
    return {str(row.get(key)) for row in rows}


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

    def test_typed_relations_hold_planner_and_review_rows(self) -> None:
        if not self.native:
            self.skipTest("knowledge worker is not available")
        from src.agents.review import cards

        store = open_store()
        project = items.create(store, "project", "Thesis", None, 2, 1.0)
        task = items.create(store, "task", "Write intro", UUID(project["id"]), 1, 4.0)
        items.set_schedule(store, UUID(task["id"]), Schedule(due_at=100.0, tz="Europe/Lisbon"))
        items.change_status(store, UUID(task["id"]), "in_progress", 5.0)
        event = cal.create_event(
            store, "Seminar", Schedule(starts_at=MONDAY + 9 * HOUR, ends_at=MONDAY + 10 * HOUR), 6.0
        )
        series = cal.set_recurrence(store, event, "FREQ=WEEKLY;BYDAY=MO", "schedule")
        store.set_preference("today.view", "week")
        note_id = store.create_note("Attention", 7.0)
        card = cards.create_card(store, note_id, 8.0, front="What is attention?", back="Focus.")
        graded = cards.grade_card(store, UUID(card["id"]), Rating.GOOD, 9.0)

        work_ids = _ids(planner_persist.work_items(), "node_id")
        self.assertIn(project["id"], work_ids)
        self.assertIn(task["id"], work_ids)
        work = {str(row["node_id"]): row for row in planner_persist.work_items()}
        self.assertEqual(int(work[project["id"]]["priority"]), 2)
        self.assertEqual(int(work[task["id"]]["priority"]), 1)

        schedules = {str(row["node_id"]): row for row in planner_persist.live_schedules()}
        self.assertEqual(float(schedules[task["id"]]["due_at"]), 100.0)
        self.assertEqual(str(schedules[task["id"]]["tz"]), "Europe/Lisbon")
        self.assertIn(str(event), schedules)

        statuses = [
            (str(row["node_id"]), float(row["at"]), str(row["status"]))
            for row in planner_persist.status_events()
        ]
        self.assertIn((task["id"], 4.0, "todo"), statuses)
        self.assertIn((task["id"], 5.0, "in_progress"), statuses)

        recs = {str(row["id"]): row for row in planner_persist.recurrences()}
        self.assertIn(str(series), recs)
        self.assertEqual(str(recs[str(series)]["rrule"]), "FREQ=WEEKLY;BYDAY=MO")

        prefs = {str(row["key"]): str(row["value"]) for row in planner_persist.preferences()}
        self.assertEqual(prefs.get("today.view"), "week")

        states = {str(row["card_id"]): row for row in planner_persist.review_states()}
        self.assertIn(card["id"], states)
        self.assertEqual(str(states[card["id"]]["state"]), graded["card"]["state"])
        self.assertEqual(int(states[card["id"]]["reps"]), 1)
        self.assertEqual(float(states[card["id"]]["last_review"]), 9.0)
        self.assertNotEqual(float(states[card["id"]]["due"]), 8.0)

        logs = planner_persist.review_logs()
        self.assertEqual(len(logs), 1)
        self.assertEqual(str(logs[0]["card_id"]), card["id"])
        self.assertEqual(int(logs[0]["rating"]), Rating.GOOD.value)
        self.assertEqual(float(logs[0]["at"]), 9.0)

        native_card = native.get_card(card["id"])
        self.assertEqual(float(native_card["created_at"]), 8.0)
        self.assertEqual(float(native_card["updated_at"]), 8.0)

    def test_cleared_snapshot_reloads_typed_rows(self) -> None:
        if not self.native:
            self.skipTest("knowledge worker is not available")
        from src.agents.review import cards

        store = open_store()
        project = items.create(store, "project", "Thesis", None, 2, 1.0)
        task = items.create(store, "task", "Write intro", UUID(project["id"]), 0, 1.0)
        items.set_schedule(store, UUID(task["id"]), Schedule(due_at=100.0, tz="Europe/Lisbon"))
        items.change_status(store, UUID(task["id"]), "in_progress", 2.0)
        event = cal.create_event(
            store, "Seminar", Schedule(starts_at=MONDAY + 9 * HOUR, ends_at=MONDAY + 10 * HOUR), 3.0
        )
        series = cal.set_recurrence(store, event, "FREQ=WEEKLY;BYDAY=MO", "schedule")
        note_id = store.create_note("Attention", 4.0)
        card = cards.create_card(store, note_id, 4.0, front="What is attention?", back="Focus.")
        cards.grade_card(store, UUID(card["id"]), Rating.GOOD, 5.0)
        parent_edge = store.contains_parent(UUID(task["id"]))
        self.assertIsNotNone(parent_edge)
        edge_id = parent_edge[0]

        planner_persist.clear_snapshot()
        reset_stores()
        again = open_store()
        loaded = items.get(again, UUID(task["id"]))
        self.assertEqual(loaded["title"], "Write intro")
        self.assertEqual(loaded["status"], "in_progress")
        self.assertEqual(loaded["parent"], project["id"])
        self.assertEqual(loaded["schedule"]["due_at"], 100.0)
        window = cal.window(again, MONDAY, MONDAY + 8 * 86_400.0)
        self.assertEqual([row["title"] for row in window], ["Seminar", "Seminar"])
        self.assertEqual(window[0]["recurrence_id"], str(series))
        restored = cards.get_card(again, UUID(card["id"]))
        self.assertEqual(restored["reps"], 1)
        self.assertEqual(restored["last_review"], 5.0)
        self.assertNotEqual(restored["state"], "new")
        reloaded_parent = again.contains_parent(UUID(task["id"]))
        self.assertIsNotNone(reloaded_parent)
        self.assertEqual(reloaded_parent[0], edge_id)

    def test_later_native_notes_survive_snapshot_reset(self) -> None:
        if not self.native:
            self.skipTest("knowledge worker is not available")
        store = open_store()
        items.create(store, "task", "Anchor task", None, 0, 1.0)
        later = native.create_note("Later note", "Body kept for search.")
        reset_stores()
        again = open_store()
        found = again.live_node(UUID(later["id"]))
        self.assertIsNotNone(found)
        self.assertEqual(found.title, "Later note")
        body = native.get_note(later["id"])
        self.assertEqual(body["body"], "Body kept for search.")

    def test_mirror_keeps_native_links_cards_and_note_bodies(self) -> None:
        if not self.native:
            self.skipTest("knowledge worker is not available")
        first = native.create_note("Alpha", "Alpha body stays.")
        second = native.create_note("Beta", "Beta body stays.")
        link = native.create_link(first["id"], second["id"], "related")
        native_card = native.create_card(first["id"], "Native front", "Native back")
        store = open_store()
        items.create(store, "task", "Planner task", None, 0, 1.0)
        self.assertEqual(native.get_note(first["id"])["body"], "Alpha body stays.")
        self.assertEqual(native.get_note(second["id"])["body"], "Beta body stays.")
        live = {
            (row["from_id"], row["to_id"], row["edge_type"])
            for row in native.list_links(first["id"])["outgoing"]
        }
        self.assertIn((first["id"], second["id"], "related"), live)
        self.assertEqual(native.get_card(native_card["id"])["front"], "Native front")
        self.assertEqual(link["id"], native.list_links(first["id"])["outgoing"][0]["id"])

    def test_native_link_keeps_existing_edge_id(self) -> None:
        if not self.native:
            self.skipTest("knowledge worker is not available")
        store = open_store()
        task = items.create(store, "task", "Write intro", None, 0, 1.0)
        note_id = store.create_note("Lemma", 1.0)
        link = native.create_link(task["id"], str(note_id), "CONCERNS")
        items.link_note(store, UUID(task["id"]), note_id, 3.0)
        outgoing = native.list_links(task["id"])["outgoing"]
        concern_ids = [row["id"] for row in outgoing if row["edge_type"] == "CONCERNS"]
        self.assertEqual(concern_ids, [link["id"]])
        live_ids = {str(row["id"]) for row in planner_persist.live_edges()}
        self.assertIn(link["id"], live_ids)

    def test_deleted_native_note_is_not_resurrected(self) -> None:
        if not self.native:
            self.skipTest("knowledge worker is not available")
        note = native.create_note("Gone note", "Body that must stay deleted.")
        store = open_store()
        found = store.live_node(UUID(note["id"]))
        self.assertIsNotNone(found)
        self.assertEqual(found.title, "Gone note")
        items.create(store, "task", "Keep snapshot warm", None, 0, 1.0)
        native.delete_note(note["id"])
        reset_stores()
        again = open_store()
        self.assertIsNone(again.live_node(UUID(note["id"])))
        titles = {row.title for row in again.nodes.values()}
        self.assertNotIn("Gone note", titles)
        with self.assertRaises(JobError):
            native.get_note(note["id"])
        items.create(again, "task", "After delete", None, 0, 2.0)
        with self.assertRaises(JobError):
            native.get_note(note["id"])
        titles_after = {row["title"] for row in native.list_notes(node_type=None)}
        self.assertNotIn("Gone note", titles_after)

    def test_flush_preserves_native_anchor_fields(self) -> None:
        if not self.native:
            self.skipTest("knowledge worker is not available")
        note = native.create_note("Anchored", "Heading body.")
        native.vault(
            "anchors_put",
            {
                "id": note["id"],
                "anchors": [
                    {
                        "slug": "intro",
                        "kind": "heading",
                        "excerpt": "short excerpt",
                        "starred": True,
                        "offset": 12,
                        "text": "full anchor text",
                    }
                ],
            },
        )
        store = open_store()
        task = items.create(store, "task", "Touch planner", None, 0, 1.0)
        items.change_status(store, UUID(task["id"]), "in_progress", 2.0)
        loaded = native.vault("anchors_get", {"id": note["id"]})
        self.assertEqual(len(loaded), 1)
        row = loaded[0]
        self.assertEqual(row["kind"], "heading")
        self.assertTrue(row["starred"])
        self.assertEqual(int(row["offset"]), 12)
        self.assertEqual(row["text"], "full anchor text")
        self.assertEqual(row["excerpt"], "short excerpt")

    def test_deleted_card_drops_review_logs(self) -> None:
        if not self.native:
            self.skipTest("knowledge worker is not available")
        from src.agents.review import cards

        store = open_store()
        note_id = store.create_note("Attention", 1.0)
        card = cards.create_card(store, note_id, 1.0, front="What is attention?", back="Focus.")
        cards.grade_card(store, UUID(card["id"]), Rating.GOOD, 2.0)
        self.assertEqual(len(planner_persist.review_logs()), 1)
        cards.delete_card(store, UUID(card["id"]))
        leftover = [
            row for row in planner_persist.review_logs() if str(row.get("card_id")) == card["id"]
        ]
        self.assertEqual(leftover, [])
        planner_persist.clear_snapshot()
        reset_stores()
        again = open_store()
        self.assertNotIn(UUID(card["id"]), again.review_cards)
        reloaded = [row for row in again.review_logs if str(row.card_id) == card["id"]]
        self.assertEqual(reloaded, [])
        native_logs = [
            row for row in planner_persist.review_logs() if str(row.get("card_id")) == card["id"]
        ]
        self.assertEqual(native_logs, [])

    def test_flush_keeps_native_review_logs_created_after_hydrate(self) -> None:
        if not self.native:
            self.skipTest("knowledge worker is not available")
        from src.agents.review import cards

        store = open_store()
        note_id = store.create_note("Attention", 1.0)
        card = cards.create_card(store, note_id, 1.0, front="What is attention?", back="Focus.")
        owned_log = "aaaaaaaa-aaaa-4aaa-8aaa-aaaaaaaaaaaa"
        planner_persist.put_review_log(
            {
                "id": owned_log,
                "card_id": card["id"],
                "rating": Rating.GOOD.value,
                "at": 2.0,
                "state_before": "new",
                "elapsed_days": 0.0,
                "scheduled_days": 1.0,
                "stability": 1.0,
                "difficulty": 5.0,
            }
        )
        later_note = native.create_note("Later card note", "Body.")
        later_card = native.create_card(later_note["id"], "Later front", "Later back")
        later_log = "bbbbbbbb-bbbb-4bbb-8bbb-bbbbbbbbbbbb"
        planner_persist.put_review_log(
            {
                "id": later_log,
                "card_id": later_card["id"],
                "rating": Rating.HARD.value,
                "at": 3.0,
                "state_before": "new",
                "elapsed_days": 0.0,
                "scheduled_days": 1.0,
                "stability": 1.0,
                "difficulty": 5.0,
            }
        )
        items.create(store, "task", "Unrelated write", None, 0, 4.0)
        kept = {str(row.get("id")) for row in planner_persist.review_logs()}
        self.assertIn(owned_log, kept)
        self.assertIn(later_log, kept)

    def test_link_note_adopts_native_concerns_created_after_hydrate(self) -> None:
        if not self.native:
            self.skipTest("knowledge worker is not available")
        store = open_store()
        task = items.create(store, "task", "Write intro", None, 0, 1.0)
        note_id = store.create_note("Lemma", 1.0)
        link = native.create_link(task["id"], str(note_id), "CONCERNS")
        items.link_note(store, UUID(task["id"]), note_id, 3.0)
        live_ids = {
            str(edge.id)
            for edge in store.live_edges()
            if edge.edge_type == "CONCERNS" and str(edge.from_id) == task["id"]
        }
        self.assertEqual(live_ids, {link["id"]})
        native_ids = [
            row["id"]
            for row in native.list_links(task["id"])["outgoing"]
            if row["edge_type"] == "CONCERNS"
        ]
        self.assertEqual(native_ids, [link["id"]])
        items.unlink_note(store, UUID(task["id"]), note_id)
        leftover = [
            row["id"]
            for row in native.list_links(task["id"])["outgoing"]
            if row["edge_type"] == "CONCERNS"
        ]
        self.assertEqual(leftover, [])
        reset_stores()
        again = open_store()
        self.assertEqual(items.linked_notes(again, UUID(task["id"])), [])

    def test_inplace_node_title_survives_reset(self) -> None:
        if not self.native:
            self.skipTest("knowledge worker is not available")
        store = open_store()
        task = items.create(store, "task", "Old title", None, 0, 1.0)
        node = store.live_node(UUID(task["id"]))
        self.assertIsNotNone(node)
        node.title = "New title"
        reset_stores()
        again = open_store()
        self.assertEqual(items.get(again, UUID(task["id"]))["title"], "New title")
        native_titles = {row["title"] for row in native.list_notes(node_type=None)}
        self.assertIn("New title", native_titles)

    def test_flush_keeps_native_anchor_slug_added_after_hydrate(self) -> None:
        if not self.native:
            self.skipTest("knowledge worker is not available")
        note = native.create_note("Anchored", "Heading body.")
        native.vault(
            "anchors_put",
            {
                "id": note["id"],
                "anchors": [
                    {
                        "slug": "intro",
                        "kind": "heading",
                        "excerpt": "short excerpt",
                        "starred": True,
                        "offset": 12,
                        "text": "full anchor text",
                    }
                ],
            },
        )
        store = open_store()
        native.vault(
            "anchors_put",
            {
                "id": note["id"],
                "anchors": [
                    {
                        "slug": "intro",
                        "kind": "heading",
                        "excerpt": "short excerpt",
                        "starred": True,
                        "offset": 12,
                        "text": "full anchor text",
                    },
                    {
                        "slug": "later",
                        "kind": "block",
                        "excerpt": "later excerpt",
                        "starred": False,
                        "offset": 40,
                        "text": "later text",
                    },
                ],
            },
        )
        items.create(store, "task", "Touch planner", None, 0, 1.0)
        loaded = {row["slug"]: row for row in native.vault("anchors_get", {"id": note["id"]})}
        self.assertEqual(set(loaded), {"intro", "later"})
        self.assertEqual(loaded["later"]["excerpt"], "later excerpt")
        self.assertEqual(int(loaded["later"]["offset"]), 40)
        self.assertEqual(loaded["later"]["text"], "later text")
        self.assertEqual(store.anchor_excerpt(UUID(note["id"]), "later"), "later excerpt")

    def test_flush_keeps_native_anchor_updated_after_hydrate(self) -> None:
        if not self.native:
            self.skipTest("knowledge worker is not available")
        note = native.create_note("Anchored", "Heading body.")
        native.vault(
            "anchors_put",
            {
                "id": note["id"],
                "anchors": [
                    {
                        "slug": "intro",
                        "kind": "heading",
                        "excerpt": "short excerpt",
                        "starred": True,
                        "offset": 12,
                        "text": "full anchor text",
                    }
                ],
            },
        )
        store = open_store()
        native.vault(
            "anchors_put",
            {
                "id": note["id"],
                "anchors": [
                    {
                        "slug": "intro",
                        "kind": "heading",
                        "excerpt": "updated excerpt",
                        "starred": False,
                        "offset": 99,
                        "text": "updated text",
                    }
                ],
            },
        )
        items.create(store, "task", "Touch planner", None, 0, 1.0)
        loaded = native.vault("anchors_get", {"id": note["id"]})
        self.assertEqual(len(loaded), 1)
        row = loaded[0]
        self.assertEqual(row["excerpt"], "updated excerpt")
        self.assertFalse(row["starred"])
        self.assertEqual(int(row["offset"]), 99)
        self.assertEqual(row["text"], "updated text")
        self.assertEqual(store.anchor_excerpt(UUID(note["id"]), "intro"), "updated excerpt")


if __name__ == "__main__":
    unittest.main()
