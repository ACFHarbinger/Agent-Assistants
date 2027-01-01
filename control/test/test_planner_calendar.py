"""Calendar window: port of Second-Mind ``planner/calendar/tests.rs``."""

from __future__ import annotations

import unittest
from datetime import datetime, timezone
from uuid import UUID

from src.agents.planner.errors import KnowledgeError
from src.agents.planner.store import KnowledgeStore
from src.agents.planner import calendar as cal
from src.agents.planner import items
from src.agents.planner.calendar import Schedule

HOUR = 3_600.0
DAY = 86_400.0


def utc(year: int, month: int, day: int, hour: int) -> float:
    return datetime(year, month, day, hour, tzinfo=timezone.utc).timestamp()


def monday() -> float:
    return utc(2026, 3, 2, 0)


def block(start: float, end: float, **extra) -> Schedule:
    return Schedule(starts_at=start, ends_at=end, **extra)


def deadline(due: float) -> Schedule:
    return Schedule(due_at=due)


def task(store: KnowledgeStore, title: str, schedule: Schedule) -> UUID:
    item = items.create(store, "task", title, None, 0, 1.0)
    items.set_schedule(store, UUID(item["id"]), schedule)
    return UUID(item["id"])


def titles(entries: list[dict]) -> list[str]:
    return [e["title"] for e in entries]


def starts(entries: list[dict]) -> list[float]:
    return [e["starts_at"] for e in entries]


class CalendarTests(unittest.TestCase):
    def setUp(self) -> None:
        self.store = KnowledgeStore()

    def test_window_tells_events_blocks_and_deadlines_apart(self) -> None:
        day = monday()
        event = cal.create_event(
            self.store, " Seminar ", block(day + 9 * HOUR, day + 10 * HOUR), 1.0
        )
        blocked = task(self.store, "Write proof", block(day + 11 * HOUR, day + 12 * HOUR))
        due = task(self.store, "Submit", deadline(day + 17 * HOUR))
        both = task(
            self.store,
            "Review",
            Schedule(starts_at=day + 13 * HOUR, ends_at=day + 14 * HOUR, due_at=day + 20 * HOUR),
        )
        dropped = task(self.store, "Abandoned", deadline(day + 15 * HOUR))
        items.change_status(self.store, dropped, "dropped", 2.0)
        items.change_status(self.store, due, "done", 2.0)
        entries = cal.window(self.store, day, day + DAY)
        self.assertEqual(titles(entries), ["Seminar", "Write proof", "Review", "Submit", "Review"])
        self.assertEqual(
            [e["kind"] for e in entries], ["block", "block", "block", "deadline", "deadline"]
        )
        self.assertEqual(UUID(entries[0]["node_id"]), event)
        self.assertEqual(entries[0]["node_type"], "event")
        self.assertIsNone(entries[0]["status"])
        self.assertEqual(entries[0]["ends_at"], day + 10 * HOUR)
        self.assertEqual(UUID(entries[1]["node_id"]), blocked)
        self.assertEqual(entries[1]["status"], "todo")
        self.assertEqual(entries[3]["status"], "done")
        self.assertIsNone(entries[3]["ends_at"])
        self.assertEqual(UUID(entries[4]["node_id"]), both)
        self.assertTrue(all(e["recurrence_id"] is None for e in entries))

    def test_window_is_half_open_and_includes_spans_that_reach_into_it(self) -> None:
        day = monday()
        cal.create_event(self.store, "Conference", block(day - 2 * DAY, day + HOUR), 1.0)
        cal.create_event(self.store, "Ended", block(day - HOUR, day), 1.0)
        cal.create_event(self.store, "Tomorrow", block(day + DAY, day + DAY + HOUR), 1.0)
        cal.create_event(self.store, "Late", block(day + 23 * HOUR, day + 25 * HOUR), 1.0)
        task(self.store, "At the start", deadline(day))
        task(self.store, "At the end", deadline(day + DAY))
        entries = cal.window(self.store, day, day + DAY)
        self.assertEqual(titles(entries), ["Conference", "At the start", "Late"])

    def test_weekly_series_expands_with_exceptions_and_outcomes(self) -> None:
        first = monday() + 9 * HOUR
        event = cal.create_event(self.store, "Group meeting", block(first, first + HOUR), 1.0)
        series = cal.set_recurrence(self.store, event, "FREQ=WEEKLY;BYDAY=MO,WE", "schedule")

        def two_weeks():
            return cal.window(self.store, monday(), monday() + 14 * DAY)

        entries = two_weeks()
        self.assertEqual(
            starts(entries), [first, first + 2 * DAY, first + 7 * DAY, first + 9 * DAY]
        )
        self.assertTrue(all(e["recurrence_id"] == str(series) for e in entries))
        self.assertTrue(all(e["ends_at"] == e["starts_at"] + HOUR for e in entries))
        keys = [e["occurrence_key"] for e in entries]
        self.assertEqual(keys[0], "2026-03-02T09:00:00")
        self.assertEqual(keys[1], "2026-03-04T09:00:00")
        cal.set_exception(self.store, series, keys[1], "cancelled", None, None)
        cal.set_exception(
            self.store, series, keys[2], "moved", first + 8 * DAY, first + 8 * DAY + 2 * HOUR
        )
        cal.log_occurrence(self.store, series, keys[0], "done", first + HOUR)
        entries = two_weeks()
        self.assertEqual(starts(entries), [first, first + 8 * DAY, first + 9 * DAY])
        self.assertEqual(entries[0]["outcome"], "done")
        self.assertEqual(entries[1]["occurrence_key"], keys[2])
        self.assertEqual(entries[1]["ends_at"], first + 8 * DAY + 2 * HOUR)
        self.assertIsNone(entries[2]["outcome"])
        cal.clear_exception(self.store, series, keys[1])
        self.assertEqual(len(two_weeks()), 4)

    def test_repeating_span_that_began_before_the_window_is_included(self) -> None:
        first = monday() + 22 * HOUR
        event = cal.create_event(self.store, "Night run", block(first, first + 4 * HOUR), 1.0)
        cal.set_recurrence(self.store, event, "FREQ=DAILY", "schedule")
        wednesday = monday() + 2 * DAY
        entries = cal.window(self.store, wednesday, wednesday + HOUR)
        self.assertEqual(starts(entries), [first + DAY])

    def test_wall_clock_time_survives_a_dst_change(self) -> None:
        first = utc(2026, 3, 27, 9)
        schedule = Schedule(starts_at=first, ends_at=first + HOUR, tz="Europe/Lisbon")
        event = cal.create_event(self.store, "Stand-up", schedule, 1.0)
        cal.set_recurrence(self.store, event, "FREQ=DAILY", "schedule")
        entries = cal.window(self.store, utc(2026, 3, 27, 0), utc(2026, 3, 31, 0))
        self.assertEqual(
            starts(entries),
            [utc(2026, 3, 27, 9), utc(2026, 3, 28, 9), utc(2026, 3, 29, 8), utc(2026, 3, 30, 8)],
        )
        self.assertEqual(entries[2]["occurrence_key"], "2026-03-29T09:00:00")

    def test_all_day_series_keeps_its_first_day_when_the_anchor_is_not_local_midnight(self) -> None:
        noon = utc(2026, 7, 1, 12)
        schedule = Schedule(starts_at=noon, ends_at=noon + DAY, all_day=True, tz="Asia/Tokyo")
        event = cal.create_event(self.store, "Retreat", schedule, 1.0)
        cal.set_recurrence(self.store, event, "FREQ=DAILY;COUNT=3", "schedule")
        entries = cal.window(self.store, utc(2026, 6, 28, 0), utc(2026, 7, 10, 0))
        keys = [e["occurrence_key"] for e in entries]
        self.assertEqual(keys, ["2026-07-01", "2026-07-02", "2026-07-03"])
        self.assertEqual(entries[0]["starts_at"], utc(2026, 6, 30, 15))
        self.assertTrue(all(e["all_day"] for e in entries))

    def test_a_repeating_deadline_gives_deadlines_and_a_repeating_block_keeps_its_one_deadline(
        self,
    ) -> None:
        due = monday() + 17 * HOUR
        report = task(self.store, "Weekly report", deadline(due))
        cal.set_recurrence(self.store, report, "FREQ=WEEKLY", "schedule")
        entries = cal.window(self.store, monday(), monday() + 15 * DAY)
        self.assertEqual(starts(entries), [due, due + 7 * DAY, due + 14 * DAY])
        self.assertTrue(all(e["kind"] == "deadline" and e["ends_at"] is None for e in entries))

        store = KnowledgeStore()
        start = monday() + 9 * HOUR
        both = Schedule(starts_at=start, ends_at=start + HOUR, due_at=monday() + 3 * DAY)
        study = task(store, "Study block", both)
        cal.set_recurrence(store, study, "FREQ=DAILY;COUNT=2", "schedule")
        entries = cal.window(store, monday(), monday() + 7 * DAY)
        self.assertEqual([e["kind"] for e in entries], ["block", "block", "deadline"])
        self.assertIsNone(entries[2]["recurrence_id"])

    def test_completion_mode_counts_from_the_last_time_it_was_done(self) -> None:
        due = monday() + 8 * HOUR
        plants = task(self.store, "Water plants", deadline(due))
        series = cal.set_recurrence(self.store, plants, "FREQ=DAILY;INTERVAL=3", "completion")

        def month():
            return cal.window(self.store, monday(), monday() + 30 * DAY)

        entries = month()
        self.assertEqual(starts(entries), [due])
        self.assertEqual(entries[0]["occurrence_key"], "2026-03-02T08:00:00")
        done_at = due + 2 * DAY + 2 * HOUR
        cal.log_occurrence(self.store, series, "2026-03-02T08:00:00", "done", done_at)
        cal.log_occurrence(self.store, series, "2026-03-01T08:00:00", "skipped", done_at + DAY)
        self.assertEqual(starts(month()), [done_at + 3 * DAY])

    def test_the_series_follows_the_schedule_and_ends_with_it(self) -> None:
        first = monday() + 9 * HOUR
        event = cal.create_event(self.store, "Lecture", block(first, first + HOUR), 1.0)
        series = cal.set_recurrence(self.store, event, "FREQ=WEEKLY;COUNT=2", "schedule")
        cal.set_exception(self.store, series, "2026-03-09T09:00:00", "skipped", None, None)

        def month():
            return cal.window(self.store, monday(), monday() + 30 * DAY)

        self.assertEqual(starts(month()), [first])
        moved = first + DAY + 2 * HOUR
        cal.set_event_schedule(self.store, event, block(moved, moved + 2 * HOUR))
        entries = month()
        self.assertEqual(starts(entries), [moved, moved + 7 * DAY])
        self.assertTrue(all(e["ends_at"] == e["starts_at"] + 2 * HOUR for e in entries))
        replaced = cal.set_recurrence(self.store, event, "FREQ=DAILY;COUNT=3", "schedule")
        self.assertNotEqual(replaced, series)
        self.assertEqual(len(month()), 3)
        with self.assertRaises(KnowledgeError):
            cal.log_occurrence(self.store, series, "2026-03-03T11:00:00", "done", 1.0)
        cal.clear_recurrence(self.store, event)
        self.assertEqual(starts(month()), [moved])
        homework = task(self.store, "Homework", deadline(first))
        cal.set_recurrence(self.store, homework, "FREQ=DAILY", "schedule")
        items.set_schedule(self.store, homework, None)
        self.assertEqual(self.store.recurrences_for(homework), [])
        self.assertEqual(titles(month()), ["Lecture"])

    def test_refuses_an_inverted_window(self) -> None:
        with self.assertRaises(KnowledgeError):
            cal.window(self.store, monday() + DAY, monday())

    def test_split_series_keeps_count_on_the_new_half(self) -> None:
        first = monday() + 9 * HOUR
        event = cal.create_event(self.store, "Stand-up", block(first, first + HOUR), 1.0)
        series = cal.set_recurrence(self.store, event, "FREQ=DAILY;COUNT=6", "schedule")
        with self.assertRaises(KnowledgeError):
            cal.split_recurrence(self.store, series, "2026-03-02T09:00:00", 1.0)
        result = cal.split_recurrence(self.store, series, "2026-03-05T09:00:00", 1.0)
        self.assertEqual(result["new_rrule"], "FREQ=DAILY;COUNT=3")
        entries = cal.window(self.store, monday(), monday() + 8 * DAY)
        self.assertEqual(
            [row["occurrence_key"] for row in entries],
            [
                "2026-03-02T09:00:00",
                "2026-03-03T09:00:00",
                "2026-03-04T09:00:00",
                "2026-03-05T09:00:00",
                "2026-03-06T09:00:00",
                "2026-03-07T09:00:00",
            ],
        )


if __name__ == "__main__":
    unittest.main()
