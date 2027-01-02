"""Today habit persist: Cozo habit_log when the worker runs, JSON otherwise."""

from __future__ import annotations

import os
import shutil
import sys
import unittest
import uuid
from datetime import date, datetime
from pathlib import Path
from unittest import mock
from zoneinfo import ZoneInfo

from src.agents import events, workers
from src.dashboard.today.habits import drop_habit_cache, reset_habits, store_path
from src.knowledge import store
from src.shared.errors import JobError

from support import ServerCase

LISBON = ZoneInfo("Europe/Lisbon")
BEFORE_START = datetime(2026, 12, 30, 3, 30, tzinfo=LISBON).timestamp()
AT_START = datetime(2026, 12, 30, 4, 0, tzinfo=LISBON).timestamp()
NOON = datetime(2026, 12, 30, 12, 0, tzinfo=LISBON).timestamp()
AFTERNOON = datetime(2026, 12, 30, 15, 0, tzinfo=LISBON).timestamp()
SCRATCH = Path.home() / "RoguePlay-Data" / "agent-scratch" / "grok-sm-habit"
HABIT_IDS = ["sleep", "walk", "outside", "exercise"]


def _scratch_home() -> Path:
    SCRATCH.mkdir(parents=True, exist_ok=True)
    home = SCRATCH / f"case-{uuid.uuid4().hex}"
    home.mkdir(parents=True)
    return home


def _worker_ready() -> bool:
    try:
        store.status()
    except (JobError, OSError):
        return False
    return True


class ScratchHomeCase(ServerCase):
    """ServerCase with CA_HOME under the isolated habit scratch directory."""

    def setUp(self) -> None:
        unittest.TestCase.setUp(self)
        self.home = _scratch_home()
        self.addCleanup(shutil.rmtree, self.home, True)
        patcher = mock.patch.dict(os.environ, {"CA_HOME": str(self.home)})
        patcher.start()
        self.addCleanup(patcher.stop)
        events.reset()
        workers.stop_all()
        self.addCleanup(workers.stop_all)
        reset_habits()
        self.start()


class HabitJsonFallbackTest(ScratchHomeCase):
    def setUp(self) -> None:
        self._python = mock.patch.dict(os.environ, {"CA_WORKER_PYTHON": sys.executable})
        self._python.start()
        self.addCleanup(self._python.stop)
        super().setUp()

    def test_json_fallback_survives_restart_without_worker(self) -> None:
        status, _, checked = self.call(
            "POST", "/today/habits/walk/checkin", {"done": True, "now": NOON}
        )
        self.assertEqual(status, 200, checked)
        self.assertTrue(checked["done"])
        self.assertEqual(checked["day"], "2026-12-30")
        self.assertTrue(store_path().is_file())
        drop_habit_cache()
        status, _, body = self.call("GET", f"/today?now={NOON}")
        self.assertEqual(status, 200, body)
        walk = next(row for row in body["habits"] if row["id"] == "walk")
        self.assertTrue(walk["done"])
        self.assertEqual(walk["outcome"], "done")
        self.assertEqual([row["id"] for row in body["habits"]], HABIT_IDS)

    def test_json_fallback_keeps_0400_boundary(self) -> None:
        status, _, checked = self.call(
            "POST", "/today/habits/sleep/checkin", {"done": True, "now": BEFORE_START}
        )
        self.assertEqual(status, 200, checked)
        self.assertEqual(checked["day"], "2026-12-29")
        drop_habit_cache()
        status, _, morning = self.call("GET", f"/today?now={AT_START}")
        self.assertEqual(status, 200, morning)
        sleep = next(row for row in morning["habits"] if row["id"] == "sleep")
        self.assertFalse(sleep["done"])
        status, _, previous = self.call("GET", f"/today?now={BEFORE_START}")
        sleep_prev = next(row for row in previous["habits"] if row["id"] == "sleep")
        self.assertTrue(sleep_prev["done"])


class HabitCozoPersistTest(ScratchHomeCase):
    def setUp(self) -> None:
        super().setUp()
        if not _worker_ready():
            self.skipTest("knowledge worker is not available")

    def test_seed_writes_only_the_four_habit_definitions(self) -> None:
        defs = store.habits_seed()
        self.assertEqual([row["id"] for row in defs], HABIT_IDS)
        rows = store.query(
            "?[node_id, tz, day_start_min, measure, period] := "
            "*habit{node_id, tz, day_start_min, measure, period @ 'NOW'}"
        )
        found = rows.get("rows") if isinstance(rows, dict) else None
        self.assertIsInstance(found, list)
        self.assertEqual(len(found), 4)
        for row in found:
            self.assertEqual(row[1], "Europe/Lisbon")
            self.assertEqual(row[2], 240)
            self.assertEqual(row[3], "binary")
            self.assertEqual(row[4], "day")

    def test_checkin_survives_restart_from_habit_log(self) -> None:
        status, _, checked = self.call(
            "POST", "/today/habits/walk/checkin", {"done": True, "now": NOON}
        )
        self.assertEqual(status, 200, checked)
        self.assertTrue(checked["done"])
        logs = store.query(
            "?[habit_id, at, period_index, outcome] := "
            "*habit_log{habit_id, at, period_index, outcome}"
        )
        rows = logs.get("rows") if isinstance(logs, dict) else []
        self.assertTrue(rows, logs)
        self.assertTrue(any(row[3] == "done" for row in rows))
        store_path().unlink(missing_ok=True)
        self.assertFalse(store_path().is_file())
        workers.stop_all()
        drop_habit_cache()
        status, _, body = self.call("GET", f"/today?now={NOON}")
        self.assertEqual(status, 200, body)
        walk = next(row for row in body["habits"] if row["id"] == "walk")
        self.assertTrue(walk["done"])
        self.assertEqual(walk["outcome"], "done")
        loaded = store.habits_load()
        self.assertEqual(loaded["walk"].get("2026-12-30"), "done")

    def test_checkin_before_0400_is_previous_habit_day_in_cozo(self) -> None:
        status, _, checked = self.call(
            "POST", "/today/habits/sleep/checkin", {"done": True, "now": BEFORE_START}
        )
        self.assertEqual(status, 200, checked)
        self.assertEqual(checked["day"], "2026-12-29")
        logs = store.query("?[period_index, outcome] := *habit_log{period_index, outcome}")
        rows = logs.get("rows") if isinstance(logs, dict) else []
        expected = date(2026, 12, 29).toordinal()
        self.assertTrue(any(row[0] == expected and row[1] == "done" for row in rows), rows)
        store_path().unlink(missing_ok=True)
        workers.stop_all()
        drop_habit_cache()
        status, _, morning = self.call("GET", f"/today?now={AT_START}")
        sleep = next(row for row in morning["habits"] if row["id"] == "sleep")
        self.assertFalse(sleep["done"])
        status, _, previous = self.call("GET", f"/today?now={BEFORE_START}")
        sleep_prev = next(row for row in previous["habits"] if row["id"] == "sleep")
        self.assertTrue(sleep_prev["done"])
        week = previous["week"]
        self.assertEqual(week["start"], "2026-12-27")
        by_day = {row["day"]: row["habits"] for row in week["days"]}
        self.assertEqual(by_day["2026-12-28"], [])
        self.assertEqual(
            by_day["2026-12-29"],
            [
                {
                    "id": "sleep",
                    "title": "Sleep",
                    "day": "2026-12-29",
                    "done": True,
                    "outcome": "done",
                }
            ],
        )

    def test_json_fallback_writes_survive_worker_recovery(self) -> None:
        status, _, checked = self.call(
            "POST", "/today/habits/walk/checkin", {"done": True, "now": NOON}
        )
        self.assertEqual(status, 200, checked)
        workers.stop_all()
        missing = mock.patch.dict(os.environ, {"CA_WORKER_PYTHON": str(self.home / "no-python")})
        missing.start()
        self.addCleanup(missing.stop)
        drop_habit_cache()
        status, _, slept = self.call(
            "POST", "/today/habits/sleep/checkin", {"done": True, "now": NOON}
        )
        self.assertEqual(status, 200, slept)
        missing.stop()
        workers.stop_all()
        drop_habit_cache()
        status, _, body = self.call("GET", f"/today?now={NOON}")
        self.assertEqual(status, 200, body)
        by_id = {row["id"]: row for row in body["habits"]}
        self.assertTrue(by_id["walk"]["done"])
        self.assertTrue(by_id["sleep"]["done"])
        loaded = store.habits_load()
        self.assertEqual(loaded["walk"].get("2026-12-30"), "done")
        self.assertEqual(loaded["sleep"].get("2026-12-30"), "done")

    def test_json_fallback_uncheck_survives_worker_recovery(self) -> None:
        status, _, checked = self.call(
            "POST", "/today/habits/walk/checkin", {"done": True, "now": NOON}
        )
        self.assertEqual(status, 200, checked)
        workers.stop_all()
        missing = mock.patch.dict(os.environ, {"CA_WORKER_PYTHON": str(self.home / "no-python")})
        missing.start()
        self.addCleanup(missing.stop)
        drop_habit_cache()
        status, _, unchecked = self.call(
            "POST", "/today/habits/walk/checkin", {"done": False, "now": NOON}
        )
        self.assertEqual(status, 200, unchecked)
        self.assertFalse(unchecked["done"])
        missing.stop()
        workers.stop_all()
        drop_habit_cache()
        status, _, body = self.call("GET", f"/today?now={NOON}")
        self.assertEqual(status, 200, body)
        walk = next(row for row in body["habits"] if row["id"] == "walk")
        self.assertFalse(walk["done"])
        loaded = store.habits_load()
        self.assertNotIn("2026-12-30", loaded["walk"])

    def test_partial_json_after_cache_delete_does_not_drop_cozo_days(self) -> None:
        status, _, checked = self.call(
            "POST", "/today/habits/walk/checkin", {"done": True, "now": NOON}
        )
        self.assertEqual(status, 200, checked)
        store_path().unlink(missing_ok=True)
        drop_habit_cache()
        status, _, body = self.call("GET", f"/today?now={NOON}")
        self.assertEqual(status, 200, body)
        walk = next(row for row in body["habits"] if row["id"] == "walk")
        self.assertTrue(walk["done"])
        workers.stop_all()
        missing = mock.patch.dict(os.environ, {"CA_WORKER_PYTHON": str(self.home / "no-python")})
        missing.start()
        self.addCleanup(missing.stop)
        drop_habit_cache()
        store_path().unlink(missing_ok=True)
        status, _, slept = self.call(
            "POST", "/today/habits/sleep/checkin", {"done": True, "now": NOON}
        )
        self.assertEqual(status, 200, slept)
        missing.stop()
        workers.stop_all()
        drop_habit_cache()
        status, _, recovered = self.call("GET", f"/today?now={NOON}")
        self.assertEqual(status, 200, recovered)
        by_id = {row["id"]: row for row in recovered["habits"]}
        self.assertTrue(by_id["walk"]["done"])
        self.assertTrue(by_id["sleep"]["done"])
        loaded = store.habits_load()
        self.assertEqual(loaded["walk"].get("2026-12-30"), "done")
        self.assertEqual(loaded["sleep"].get("2026-12-30"), "done")

    def test_afternoon_fallback_uncheck_survives_worker_recovery(self) -> None:
        status, _, checked = self.call(
            "POST", "/today/habits/walk/checkin", {"done": True, "now": AFTERNOON}
        )
        self.assertEqual(status, 200, checked)
        workers.stop_all()
        missing = mock.patch.dict(os.environ, {"CA_WORKER_PYTHON": str(self.home / "no-python")})
        missing.start()
        self.addCleanup(missing.stop)
        drop_habit_cache()
        status, _, unchecked = self.call(
            "POST", "/today/habits/walk/checkin", {"done": False, "now": AFTERNOON}
        )
        self.assertEqual(status, 200, unchecked)
        missing.stop()
        workers.stop_all()
        drop_habit_cache()
        status, _, body = self.call("GET", f"/today?now={AFTERNOON}")
        self.assertEqual(status, 200, body)
        walk = next(row for row in body["habits"] if row["id"] == "walk")
        self.assertFalse(walk["done"])
        loaded = store.habits_load()
        self.assertNotIn("2026-12-30", loaded["walk"])

    def test_afternoon_fallback_recheck_survives_worker_recovery(self) -> None:
        status, _, checked = self.call(
            "POST", "/today/habits/walk/checkin", {"done": True, "now": AFTERNOON}
        )
        self.assertEqual(status, 200, checked)
        status, _, cleared = self.call(
            "POST", "/today/habits/walk/checkin", {"done": False, "now": AFTERNOON}
        )
        self.assertEqual(status, 200, cleared)
        workers.stop_all()
        missing = mock.patch.dict(os.environ, {"CA_WORKER_PYTHON": str(self.home / "no-python")})
        missing.start()
        self.addCleanup(missing.stop)
        drop_habit_cache()
        status, _, again = self.call(
            "POST", "/today/habits/walk/checkin", {"done": True, "now": AFTERNOON}
        )
        self.assertEqual(status, 200, again)
        missing.stop()
        workers.stop_all()
        drop_habit_cache()
        status, _, body = self.call("GET", f"/today?now={AFTERNOON}")
        self.assertEqual(status, 200, body)
        walk = next(row for row in body["habits"] if row["id"] == "walk")
        self.assertTrue(walk["done"])
        loaded = store.habits_load()
        self.assertEqual(loaded["walk"].get("2026-12-30"), "done")


class HabitTodayShapeTest(ServerCase):
    def setUp(self) -> None:
        super().setUp()
        reset_habits()
        self.start()

    def test_today_json_shape_is_unchanged(self) -> None:
        status, _, body = self.call("GET", f"/today?now={NOON}")
        self.assertEqual(status, 200, body)
        self.assertEqual(body["timezone"], "Europe/Lisbon")
        self.assertEqual(body["day_start"], "04:00")
        self.assertEqual([row["id"] for row in body["habits"]], HABIT_IDS)
        row = body["habits"][0]
        self.assertEqual(
            set(row),
            {"id", "title", "measure", "period", "tz", "day", "done", "outcome"},
        )
        status, _, checked = self.call(
            "POST", "/today/habits/exercise/checkin", {"done": True, "now": NOON}
        )
        self.assertEqual(status, 200, checked)
        self.assertEqual(
            set(checked),
            {"id", "title", "measure", "period", "tz", "day", "done", "outcome"},
        )
