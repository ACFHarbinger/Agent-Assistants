"""HTTP routes for planner items and calendar."""

from __future__ import annotations

from datetime import datetime, timezone

from src.agents.planner.store import open_store
from support import ServerCase

NOW = 1.0
HOUR = 3_600.0
DAY = 86_400.0
MONDAY = datetime(2026, 3, 2, tzinfo=timezone.utc).timestamp()


class PlannerRoutesTest(ServerCase):
    def setUp(self) -> None:
        super().setUp()
        self.start()

    def test_create_list_tree_and_status(self) -> None:
        status, _, project = self.call(
            "POST",
            "/ca/planner/items",
            {"kind": "project", "title": "Thesis", "now": NOW},
        )
        self.assertEqual(status, 200, project)
        self.assertEqual(project["status"], "todo")
        status, _, task = self.call(
            "POST",
            "/ca/planner/items",
            {"kind": "task", "title": "Write", "parent": project["id"], "priority": 2, "now": NOW},
        )
        self.assertEqual(status, 200, task)
        status, _, listed = self.call("GET", f"/ca/planner/items?parent={project['id']}")
        self.assertEqual([row["title"] for row in listed], ["Write"])
        status, _, tree = self.call("GET", f"/ca/planner/items/{project['id']}/tree")
        self.assertEqual(tree["children"][0]["item"]["title"], "Write")
        status, _, applied = self.call(
            "POST",
            f"/ca/planner/items/{task['id']}/status",
            {"status": "done", "now": 2.0},
        )
        self.assertEqual(applied["outcome"], "applied")
        self.assertEqual(applied["item"]["status"], "done")

    def test_prerequisites_block_done(self) -> None:
        _, _, write = self.call(
            "POST", "/ca/planner/items", {"kind": "task", "title": "Write", "now": NOW}
        )
        _, _, read = self.call(
            "POST", "/ca/planner/items", {"kind": "task", "title": "Read", "now": NOW}
        )
        status, _, _ = self.call(
            "POST",
            f"/ca/planner/items/{write['id']}/prerequisites",
            {"prerequisite": read["id"], "now": NOW},
        )
        self.assertEqual(status, 200)
        status, _, blocked = self.call(
            "POST",
            f"/ca/planner/items/{write['id']}/status",
            {"status": "done", "now": 2.0},
        )
        self.assertEqual(blocked["outcome"], "blocked")
        self.assertEqual(blocked["blockers"][0]["title"], "Read")

    def test_calendar_weekly_series(self) -> None:
        first = MONDAY + 9 * HOUR
        status, _, created = self.call(
            "POST",
            "/ca/planner/events",
            {
                "title": "Group meeting",
                "schedule": {
                    "starts_at": first,
                    "ends_at": first + HOUR,
                    "due_at": None,
                    "all_day": False,
                    "tz": "UTC",
                },
                "now": NOW,
            },
        )
        self.assertEqual(status, 200, created)
        status, _, series = self.call(
            "POST",
            f"/ca/planner/events/{created['id']}/recurrence",
            {"rrule": "FREQ=WEEKLY;BYDAY=MO,WE", "mode": "schedule"},
        )
        self.assertEqual(status, 200, series)
        end = MONDAY + 14 * DAY
        status, _, window = self.call("GET", f"/ca/planner/calendar?from={MONDAY}&to={end}")
        self.assertEqual(status, 200, window)
        self.assertEqual(len(window), 4)
        self.assertEqual(window[0]["occurrence_key"], "2026-03-02T09:00:00")

    def test_unknown_item_is_404(self) -> None:
        missing = "00000000-0000-0000-0000-000000000001"
        status, _, payload = self.call("GET", f"/ca/planner/items/{missing}")
        self.assertEqual(status, 404)
        self.assertIn("error", payload)

    def test_note_link_round_trip(self) -> None:
        _, _, task = self.call(
            "POST", "/ca/planner/items", {"kind": "task", "title": "T", "now": NOW}
        )
        note_id = str(open_store().create_note("Note", NOW))
        status, _, _ = self.call(
            "POST",
            f"/ca/planner/items/{task['id']}/notes",
            {"note_id": note_id, "now": 2.0},
        )
        self.assertEqual(status, 200)
        status, _, listed = self.call("GET", f"/ca/planner/items?linked_note={note_id}")
        self.assertEqual([row["id"] for row in listed], [task["id"]])


class PlannerRoutesTestIds(ServerCase):
    """Sanity: the family is in the assembled table."""

    def test_family_is_registered(self) -> None:
        from src.agents.routes import all_routes

        paths = {(row.method, row.path) for row in all_routes()}
        self.assertIn(("GET", "/ca/planner/items"), paths)
        self.assertIn(("GET", "/ca/planner/calendar"), paths)
        self.assertIn(("POST", "/ca/planner/events"), paths)
        self.assertIn(("POST", "/ca/planner/ics/import"), paths)
        self.assertIn(("GET", "/ca/planner/ics/export"), paths)
        self.assertIn(("POST", "/ca/planner/recurrence/{id}/split"), paths)
