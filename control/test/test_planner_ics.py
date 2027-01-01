"""ICS import/export and split-series over the planner calendar."""

from __future__ import annotations

import os
import unittest
from datetime import UTC, datetime
from pathlib import Path
from uuid import UUID
from zoneinfo import ZoneInfo

from src.agents.planner import calendar as cal
from src.agents.planner import ics
from src.agents.planner.calendar import Schedule
from src.agents.planner.errors import KnowledgeError
from src.agents.planner.store import KnowledgeStore

from support import ServerCase, TempHome

LISBON = ZoneInfo("Europe/Lisbon")
HOUR = 3_600.0
DAY = 86_400.0
NOW = 1.0


def wrap(events: str) -> str:
    return f"BEGIN:VCALENDAR\r\nVERSION:2.0\r\nPRODID:-//Test//EN\r\n{events}\r\nEND:VCALENDAR\r\n"


SIMPLE = wrap(
    "BEGIN:VEVENT\r\n"
    "UID:seminar\r\n"
    "DTSTART;TZID=Europe/Lisbon:20260320T090000\r\n"
    "DTEND;TZID=Europe/Lisbon:20260320T100000\r\n"
    "SUMMARY:Seminar\r\n"
    "END:VEVENT"
)


def lisbon(year: int, month: int, day: int, hour: int) -> float:
    return datetime(year, month, day, hour, tzinfo=LISBON).timestamp()


class PlannerIcsTests(TempHome):
    def setUp(self) -> None:
        super().setUp()
        self.store = KnowledgeStore()

    def test_import_then_export_keeps_title_start_and_timezone(self) -> None:
        report = ics.import_text(self.store, SIMPLE, "UTC", NOW)
        self.assertEqual(len(report.created), 1, report)
        text, exported = ics.export_text(self.store)
        self.assertEqual(exported.events, 1)
        self.assertIn("SUMMARY:Seminar", text)
        self.assertIn("DTSTART;TZID=Europe/Lisbon:20260320T090000", text)
        self.assertIn("TZID=Europe/Lisbon", text)
        restored = KnowledgeStore()
        again = ics.import_text(restored, text, "UTC", NOW)
        self.assertEqual(len(again.created), 1, again)
        entries = cal.window(restored, lisbon(2026, 3, 20, 0), lisbon(2026, 3, 21, 0))
        self.assertEqual(entries[0]["title"], "Seminar")
        self.assertEqual(entries[0]["starts_at"], lisbon(2026, 3, 20, 9))
        self.assertEqual(entries[0]["tz"], "Europe/Lisbon")

    def test_path_escape_is_refused(self) -> None:
        with self.assertRaises(KnowledgeError) as raised:
            ics.checked_ics_path("../outside.ics", must_exist=False)
        self.assertIn("escapes", str(raised.exception))
        with self.assertRaises(KnowledgeError):
            ics.import_file(self.store, "/etc/passwd", "UTC", NOW)
        with self.assertRaises(KnowledgeError):
            ics.export_file(self.store, str(Path("/tmp") / "escape.ics"))

    def test_file_round_trip_stays_under_the_data_root(self) -> None:
        home = Path(os.environ["CA_HOME"])
        source = home / "in.ics"
        source.write_text(SIMPLE, encoding="utf-8")
        report = ics.import_file(self.store, "in.ics", "UTC", NOW)
        self.assertEqual(len(report.created), 1, report)
        dest = home / "out.ics"
        ics.export_file(self.store, "out.ics")
        written = dest.read_text(encoding="utf-8")
        self.assertIn("SUMMARY:Seminar", written)
        self.assertIn("DTSTART;TZID=Europe/Lisbon:20260320T090000", written)
        with self.assertRaises(KnowledgeError):
            ics.export_file(self.store, "out.ics")

    def test_split_keeps_count_and_refuses_the_first_occurrence(self) -> None:
        start = datetime(2026, 3, 2, 9, tzinfo=UTC).timestamp()
        event = cal.create_event(
            self.store, "Stand-up", Schedule(start, start + HOUR, tz="UTC"), NOW
        )
        series = cal.set_recurrence(self.store, event, "FREQ=DAILY;COUNT=6", "schedule")
        with self.assertRaises(KnowledgeError) as first:
            cal.split_recurrence(self.store, series, "2026-03-02T09:00:00", NOW)
        self.assertIn("first occurrence", str(first.exception))
        result = cal.split_recurrence(self.store, series, "2026-03-05T09:00:00", NOW)
        self.assertEqual(result["new_rrule"], "FREQ=DAILY;COUNT=3")
        self.assertIn("UNTIL=", result["old_rrule"])
        left = cal.window(self.store, start, start + 3 * DAY)
        right = cal.window(
            self.store,
            datetime(2026, 3, 5, 0, tzinfo=UTC).timestamp(),
            datetime(2026, 3, 9, 0, tzinfo=UTC).timestamp(),
        )
        self.assertEqual(
            [row["occurrence_key"] for row in left],
            [
                "2026-03-02T09:00:00",
                "2026-03-03T09:00:00",
                "2026-03-04T09:00:00",
            ],
        )
        self.assertEqual(
            [row["occurrence_key"] for row in right],
            [
                "2026-03-05T09:00:00",
                "2026-03-06T09:00:00",
                "2026-03-07T09:00:00",
            ],
        )
        self.assertEqual(UUID(result["new_id"]), UUID(right[0]["node_id"]))

    def test_split_keeps_a_repeating_task_as_a_task(self) -> None:
        from src.agents.planner import items

        start = datetime(2026, 3, 2, 9, tzinfo=UTC).timestamp()
        task = items.create(self.store, "task", "Deadline chore", None, 1, NOW)
        task_id = UUID(task["id"])
        items.set_schedule(self.store, task_id, Schedule(None, None, start, False, "UTC"))
        series = cal.set_recurrence(self.store, task_id, "FREQ=DAILY;COUNT=6", "schedule")
        result = cal.split_recurrence(self.store, series, "2026-03-05T09:00:00", NOW)
        new_id = UUID(result["new_id"])
        new_item = items.get(self.store, new_id)
        self.assertEqual(new_item["kind"], "task")
        self.assertEqual(
            new_item["schedule"]["due_at"], datetime(2026, 3, 5, 9, tzinfo=UTC).timestamp()
        )
        self.assertIsNone(new_item["schedule"]["starts_at"])
        listed = {row["id"] for row in items.list_items(self.store, {"kind": "task"})}
        self.assertIn(str(new_id), listed)

        block_start = datetime(2026, 3, 2, 9, tzinfo=UTC).timestamp()
        timed = items.create(self.store, "task", "Timed chore", None, 1, NOW)
        timed_id = UUID(timed["id"])
        items.set_schedule(
            self.store,
            timed_id,
            Schedule(block_start, block_start + HOUR, None, False, "UTC"),
        )
        timed_series = cal.set_recurrence(self.store, timed_id, "FREQ=DAILY;COUNT=6", "schedule")
        timed_split = cal.split_recurrence(self.store, timed_series, "2026-03-05T09:00:00", NOW)
        timed_new = items.get(self.store, UUID(timed_split["new_id"]))
        self.assertEqual(timed_new["kind"], "task")
        self.assertEqual(
            timed_new["schedule"]["starts_at"],
            datetime(2026, 3, 5, 9, tzinfo=UTC).timestamp(),
        )
        self.assertEqual(
            timed_new["schedule"]["ends_at"],
            datetime(2026, 3, 5, 10, tzinfo=UTC).timestamp(),
        )


class PlannerIcsRouteTests(ServerCase):
    def setUp(self) -> None:
        super().setUp()
        self.start()

    def test_import_export_and_split_routes(self) -> None:
        status, _, imported = self.call(
            "POST",
            "/ca/planner/ics/import",
            {"text": SIMPLE, "timezone": "UTC", "now": NOW},
        )
        self.assertEqual(status, 200, imported)
        self.assertEqual(len(imported["created"]), 1)
        status, _, exported = self.call("GET", "/ca/planner/ics/export")
        self.assertEqual(status, 200, exported)
        self.assertIn("SUMMARY:Seminar", exported["ics"])
        self.assertIn("DTSTART;TZID=Europe/Lisbon:20260320T090000", exported["ics"])

        source = self.home / "route-in.ics"
        source.write_text(SIMPLE, encoding="utf-8")
        status, _, refused_get = self.call(
            "GET", "/ca/planner/ics/import?path=route-in.ics&timezone=UTC&now=1"
        )
        self.assertIn(status, {404, 405}, refused_get)
        status, _, after_get = self.call("GET", "/ca/planner/ics/export")
        self.assertEqual(status, 200, after_get)
        self.assertEqual(after_get["ics"].count("SUMMARY:Seminar"), 1)
        status, _, from_file = self.call(
            "POST",
            "/ca/planner/ics/import",
            {"path": "route-in.ics", "timezone": "UTC", "now": 1},
        )
        self.assertEqual(status, 200, from_file)
        self.assertEqual(len(from_file["created"]), 1)

        status, _, escaped = self.call(
            "POST", "/ca/planner/ics/import", {"path": "../outside.ics", "timezone": "UTC"}
        )
        self.assertEqual(status, 400, escaped)
        self.assertIn("escapes", escaped["error"])

        start = datetime(2026, 3, 2, 9, tzinfo=UTC).timestamp()
        status, _, created = self.call(
            "POST",
            "/ca/planner/events",
            {
                "title": "Stand-up",
                "schedule": {
                    "starts_at": start,
                    "ends_at": start + HOUR,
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
            {"rrule": "FREQ=DAILY;COUNT=6", "mode": "schedule"},
        )
        self.assertEqual(status, 200, series)
        status, _, refused = self.call(
            "POST",
            f"/ca/planner/recurrence/{series['id']}/split",
            {"occurrence_key": "2026-03-02T09:00:00", "now": NOW},
        )
        self.assertEqual(status, 400, refused)
        self.assertIn("first occurrence", refused["error"])
        status, _, split = self.call(
            "POST",
            f"/ca/planner/recurrence/{series['id']}/split",
            {"occurrence_key": "2026-03-05T09:00:00", "now": NOW},
        )
        self.assertEqual(status, 200, split)
        self.assertEqual(split["new_rrule"], "FREQ=DAILY;COUNT=3")

        status, _, written = self.call("POST", "/ca/planner/ics/export", {"path": "route-out.ics"})
        self.assertEqual(status, 200, written)
        self.assertTrue((self.home / "route-out.ics").is_file())
        status, _, blocked = self.call("POST", "/ca/planner/ics/export", {"path": "../escape.ics"})
        self.assertEqual(status, 400, blocked)


if __name__ == "__main__":
    unittest.main()
