"""Hands-on time log: Cross enters minutes; empty days stay empty (#653)."""

from __future__ import annotations

import json
import os
import tempfile
import unittest
from datetime import datetime
from pathlib import Path
from unittest.mock import patch
from zoneinfo import ZoneInfo

from src.dashboard import time_log
from src.shared.errors import JobError

LISBON = ZoneInfo("Europe/Lisbon")
# 2026-12-30 is a Wednesday; the Lisbon habit week starts Sunday 2026-12-27.
NOON = datetime(2026, 12, 30, 12, 0, tzinfo=LISBON).timestamp()
BEFORE_START = datetime(2026, 12, 30, 3, 30, tzinfo=LISBON).timestamp()


class TimeLogTests(unittest.TestCase):
    def setUp(self) -> None:
        self._tmp = tempfile.TemporaryDirectory()
        self.root = Path(self._tmp.name)
        self.data = self.root / "data"
        self.data.mkdir()
        self.env_patch = patch.dict(
            os.environ,
            {"ROGUE_PLAY_DATA": str(self.data)},
            clear=False,
        )
        self.env_patch.start()

    def tearDown(self) -> None:
        self.env_patch.stop()
        self._tmp.cleanup()

    def test_empty_log_has_no_days_and_writes_nothing(self) -> None:
        report = time_log.list_log()
        self.assertEqual(report["days"], [])
        self.assertEqual(report["totals"]["recorded_days"], 0)
        self.assertFalse((self.data / "dashboard" / "time_log.json").exists())
        day = time_log.list_log({"date": ["2026-12-30"]})["day"]
        self.assertEqual(day, {"date": "2026-12-30", "recorded": False})
        self.assertNotIn("hand_minutes", day)
        self.assertNotIn("delegated_minutes", day)

    def test_save_records_only_entered_minutes(self) -> None:
        saved = time_log.save_day(
            {
                "date": "2026-12-30",
                "hand_minutes": 90,
                "delegated_minutes": 40,
                "note": "card sketches",
            }
        )
        self.assertTrue(saved["day"]["recorded"])
        self.assertEqual(saved["day"]["hand_minutes"], 90)
        self.assertEqual(saved["day"]["delegated_minutes"], 40)
        self.assertEqual(saved["totals"]["hand_minutes"], 90)
        self.assertEqual(saved["totals"]["delegated_minutes"], 40)
        loaded = time_log.list_log({"date": ["2026-12-30"]})
        self.assertEqual(loaded["day"]["note"], "card sketches")
        empty = time_log.list_log({"date": ["2026-12-29"]})["day"]
        self.assertEqual(empty["recorded"], False)
        self.assertNotIn("hand_minutes", empty)

    def test_explicit_zero_is_kept_and_blank_fields_are_refused(self) -> None:
        time_log.save_day({"date": "2026-12-28", "hand_minutes": 0, "delegated_minutes": 15})
        day = time_log.list_log({"date": ["2026-12-28"]})["day"]
        self.assertEqual(day["hand_minutes"], 0)
        with self.assertRaises(JobError):
            time_log.save_day({"date": "2026-12-27", "hand_minutes": 10})
        with self.assertRaises(JobError):
            time_log.save_day({"date": "2026-12-27", "hand_minutes": True, "delegated_minutes": 1})

    def test_clear_returns_the_day_to_empty(self) -> None:
        time_log.save_day({"date": "2026-12-30", "hand_minutes": 20, "delegated_minutes": 5})
        cleared = time_log.clear_day({"date": ["2026-12-30"]})
        self.assertEqual(cleared["day"], {"date": "2026-12-30", "recorded": False})
        self.assertEqual(cleared["days"], [])
        self.assertFalse((self.data / "dashboard" / "time_log.json").exists())

    def test_week_is_sunday_start_and_empty_days_stay_unrecorded(self) -> None:
        time_log.save_day({"date": "2026-12-30", "hand_minutes": 90, "delegated_minutes": 40})
        time_log.save_day({"date": "2026-12-26", "hand_minutes": 15, "delegated_minutes": 5})
        week = time_log.list_week(NOON)
        self.assertEqual(week["start"], "2026-12-27")
        self.assertEqual(week["end"], "2027-01-02")
        self.assertEqual(
            [row["date"] for row in week["days"]],
            [
                "2026-12-27",
                "2026-12-28",
                "2026-12-29",
                "2026-12-30",
                "2026-12-31",
                "2027-01-01",
                "2027-01-02",
            ],
        )
        by_date = {row["date"]: row for row in week["days"]}
        self.assertEqual(by_date["2026-12-27"], {"date": "2026-12-27", "recorded": False})
        self.assertNotIn("hand_minutes", by_date["2026-12-27"])
        self.assertNotIn("delegated_minutes", by_date["2026-12-27"])
        self.assertTrue(by_date["2026-12-30"]["recorded"])
        self.assertEqual(by_date["2026-12-30"]["hand_minutes"], 90)
        self.assertEqual(by_date["2026-12-30"]["delegated_minutes"], 40)
        self.assertEqual(week["totals"]["recorded_days"], 1)
        self.assertEqual(week["totals"]["hand_minutes"], 90)
        self.assertEqual(week["totals"]["delegated_minutes"], 40)
        stored = (self.data / "dashboard" / "time_log.json").read_text(encoding="utf-8")
        self.assertNotIn("2026-12-27", stored)

    def test_week_before_0400_stays_on_the_previous_habit_day(self) -> None:
        time_log.save_day({"date": "2026-12-29", "hand_minutes": 25, "delegated_minutes": 10})
        week = time_log.list_week(BEFORE_START)
        self.assertEqual(week["start"], "2026-12-27")
        by_date = {row["date"]: row for row in week["days"]}
        self.assertTrue(by_date["2026-12-29"]["recorded"])
        self.assertEqual(by_date["2026-12-29"]["hand_minutes"], 25)
        self.assertEqual(by_date["2026-12-30"]["recorded"], False)

    def test_store_stays_under_the_isolated_data_root(self) -> None:
        time_log.save_day({"date": "2026-12-30", "hand_minutes": 1, "delegated_minutes": 2})
        path = self.data / "dashboard" / "time_log.json"
        self.assertTrue(path.is_file())
        payload = json.loads(path.read_text(encoding="utf-8"))
        self.assertEqual(payload["schema"], "rp-time-log@1")
        self.assertIn("2026-12-30", payload["days"])
        real = Path.home() / "RoguePlay-Data" / "dashboard" / "time_log.json"
        if real.is_file():
            self.assertNotEqual(path.resolve(), real.resolve())


if __name__ == "__main__":
    unittest.main()
