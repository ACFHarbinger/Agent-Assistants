"""XP award log: award, idempotent source, daily cap, no-loss, and backfill."""

from __future__ import annotations

import json
import os
import unittest
import uuid
from datetime import UTC, datetime
from pathlib import Path

from src.agents.planner.store import reset_stores
from src.knowledge import store
from src.knowledge import xp as xp_store
from src.shared.errors import JobError

SCRATCH = Path.home() / "RoguePlay-Data" / "agent-scratch" / "grok-sm-xp"
NOW = 1_700_000_000.0
OFFSET = 0


def _worker_ready() -> bool:
    try:
        store.status(db=":memory:")
    except (JobError, OSError):
        return False
    return True


class XpAwardTest(unittest.TestCase):
    def setUp(self) -> None:
        if not _worker_ready():
            self.skipTest("knowledge worker is not available")
        SCRATCH.mkdir(parents=True, exist_ok=True)
        self.home = SCRATCH / f"xp-{uuid.uuid4().hex}"
        self.home.mkdir(parents=True, exist_ok=True)
        self._old_home = os.environ.get("CA_HOME")
        os.environ["CA_HOME"] = str(self.home)
        reset_stores()
        self.db = str(self.home / "knowledge" / "store.db")
        store.migrate(db=self.db)

    def tearDown(self) -> None:
        reset_stores()
        if self._old_home is None:
            os.environ.pop("CA_HOME", None)
        else:
            os.environ["CA_HOME"] = self._old_home

    def _task(self, title: str = "Write") -> str:
        task_id = str(uuid.uuid4())
        xp_store.seed(
            {"kind": "node", "id": task_id, "title": title, "node_type": "task", "at": NOW},
            db=self.db,
        )
        return task_id

    def test_completed_task_awards_once(self) -> None:
        task_id = self._task()
        first = xp_store.award_task(task_id, NOW, db=self.db, utc_offset_secs=OFFSET)
        second = xp_store.award_task(task_id, NOW + 10.0, db=self.db, utc_offset_secs=OFFSET)
        self.assertEqual(first["xp"], xp_store.XP_PER_TASK)
        self.assertTrue(first["recorded"])
        self.assertEqual(second["xp"], 0)
        self.assertTrue(second["already"])
        summary = xp_store.summary(now=NOW, utc_offset_secs=OFFSET, db=self.db)
        self.assertEqual(summary["total_xp"], xp_store.XP_PER_TASK)
        awards = xp_store.awards(db=self.db)
        self.assertEqual(len(awards), 1)
        self.assertEqual(awards[0]["source"], f"task:{task_id}")

    def test_uncomplete_and_delete_keep_the_award(self) -> None:
        task_id = self._task()
        xp_store.seed(
            {"kind": "status", "id": task_id, "status": "done", "at": NOW},
            db=self.db,
        )
        xp_store.award_task(task_id, NOW, db=self.db, utc_offset_secs=OFFSET)
        xp_store.seed(
            {"kind": "status", "id": task_id, "status": "todo", "at": NOW + 5.0},
            db=self.db,
        )
        xp_store.award_task(task_id, NOW + 10.0, db=self.db, utc_offset_secs=OFFSET)
        xp_store.seed({"kind": "retract_node", "id": task_id}, db=self.db)
        summary = xp_store.summary(now=NOW, utc_offset_secs=OFFSET, db=self.db)
        self.assertEqual(summary["total_xp"], xp_store.XP_PER_TASK)
        awards = xp_store.awards(db=self.db)
        self.assertEqual(len(awards), 1)
        self.assertEqual(awards[0]["xp"], xp_store.XP_PER_TASK)

    def test_daily_cap_records_later_source_as_zero(self) -> None:
        paid = 0
        recorded = 0
        for index in range(9):
            task_id = self._task(f"Task {index}")
            result = xp_store.award_task(
                task_id, NOW + float(index), db=self.db, utc_offset_secs=OFFSET
            )
            paid += int(result["xp"])
            recorded += 1
        self.assertEqual(recorded, 9)
        self.assertEqual(paid, xp_store.DEFAULT_DAILY_CAP_XP)
        awards = xp_store.awards(db=self.db)
        self.assertEqual(len(awards), 9)
        zeros = [row for row in awards if row["xp"] == 0]
        self.assertEqual(len(zeros), 1)
        later = self._task("Tomorrow")
        next_day = xp_store.award_task(later, NOW + 86_400.0, db=self.db, utc_offset_secs=OFFSET)
        self.assertEqual(next_day["xp"], xp_store.XP_PER_TASK)
        summary = xp_store.summary(now=NOW + 86_400.0, utc_offset_secs=OFFSET, db=self.db)
        self.assertEqual(summary["total_xp"], xp_store.DEFAULT_DAILY_CAP_XP + xp_store.XP_PER_TASK)

    def test_habit_source_is_once_per_day_and_survives_log_delete(self) -> None:
        habit_id = str(uuid.uuid4())
        xp_store.seed(
            {"kind": "node", "id": habit_id, "title": "Walk", "node_type": "habit", "at": NOW},
            db=self.db,
        )
        xp_store.seed(
            {"kind": "habit_log", "habit_id": habit_id, "at": NOW, "outcome": "done"},
            db=self.db,
        )
        first = xp_store.award_habit(habit_id, NOW, db=self.db, utc_offset_secs=OFFSET)
        second = xp_store.award_habit(habit_id, NOW + 30.0, db=self.db, utc_offset_secs=OFFSET)
        self.assertEqual(first["xp"], xp_store.XP_PER_HABIT)
        self.assertEqual(second["xp"], 0)
        swept = xp_store.sweep_cozo(now=NOW, db=self.db, utc_offset_secs=OFFSET)
        self.assertEqual(swept["paid"], 0)
        self.assertEqual(first["source"], f"habit:{habit_id}:{int(NOW // 86400)}")
        xp_store.seed({"kind": "clear_habit_log", "habit_id": habit_id}, db=self.db)
        summary = xp_store.summary(now=NOW, utc_offset_secs=OFFSET, db=self.db)
        self.assertEqual(summary["total_xp"], xp_store.XP_PER_HABIT)

    def test_backfill_runs_once_and_clears_the_marker(self) -> None:
        habit_id = str(uuid.uuid4())
        task_id = self._task("History")
        event_id = str(uuid.uuid4())
        xp_store.seed(
            {"kind": "node", "id": habit_id, "title": "Sleep", "node_type": "habit", "at": NOW},
            db=self.db,
        )
        xp_store.seed(
            {"kind": "habit_log", "habit_id": habit_id, "at": NOW - 100.0, "outcome": "done"},
            db=self.db,
        )
        xp_store.seed(
            {"kind": "status", "id": task_id, "status": "done", "at": NOW - 50.0},
            db=self.db,
        )
        xp_store.seed(
            {"kind": "node", "id": event_id, "title": "Standup", "node_type": "event", "at": NOW},
            db=self.db,
        )
        xp_store.seed(
            {
                "kind": "schedule",
                "id": event_id,
                "starts_at": NOW - 3_600.0,
                "ends_at": NOW - 1_800.0,
            },
            db=self.db,
        )
        xp_store.seed({"kind": "pending"}, db=self.db)
        first = xp_store.backfill(now=NOW, utc_offset_secs=OFFSET, db=self.db)
        self.assertTrue(first["ran"])
        summary = xp_store.summary(now=NOW, utc_offset_secs=OFFSET, db=self.db)
        self.assertFalse(summary["pending_backfill"])
        expected = xp_store.XP_PER_HABIT + xp_store.XP_PER_TASK + xp_store.XP_PER_TASK
        self.assertEqual(summary["total_xp"], expected)
        task_award = next(
            row for row in xp_store.awards(db=self.db) if row["source"] == f"task:{task_id}"
        )
        self.assertEqual(task_award["occurred_at"], NOW - 50.0)
        self.assertEqual(task_award["day"], int(((NOW - 50.0) + OFFSET) // 86400))
        self.assertNotEqual(task_award["day"], 0)
        second = xp_store.backfill(now=NOW, utc_offset_secs=OFFSET, db=self.db)
        self.assertFalse(second["ran"])
        again = xp_store.summary(now=NOW, utc_offset_secs=OFFSET, db=self.db)
        self.assertEqual(again["total_xp"], expected)
        self.assertFalse(again["pending_backfill"])

    def test_today_checkin_pays_once_across_cozo_and_json_per_habit_day(self) -> None:
        from src.agents.planner import xp as planner_xp
        from src.dashboard.today import habits

        self.addCleanup(habits.drop_habit_cache)
        before = datetime(2026, 12, 30, 3, 30, tzinfo=UTC).timestamp()
        start = datetime(2026, 12, 30, 4, tzinfo=UTC).timestamp()
        node_id = next(row["node_id"] for row in store.habits_seed() if row["id"] == "walk")
        habits.checkin("walk", before, True)
        first = planner_xp.sweep(now=before, utc_offset_secs=OFFSET)
        self.assertEqual(first["total_xp"], xp_store.XP_PER_HABIT)
        (award,) = xp_store.awards(db=self.db)
        day = int(start // 86400) - 1
        self.assertEqual(award["source"], f"habit:walk:{day}")
        self.assertEqual(award["day"], day)
        self.assertEqual(award["node_id"], node_id)
        self.assertEqual(award["occurred_at"], before)
        self.assertTrue(xp_store.award_habit(node_id, before, db=self.db)["already"])

        habits.checkin("walk", start, True)
        second = planner_xp.sweep(now=start, utc_offset_secs=OFFSET)
        self.assertEqual(second["total_xp"], 2 * xp_store.XP_PER_HABIT)
        again = planner_xp.sweep(now=start, utc_offset_secs=14 * 3600)
        self.assertEqual(again["paid"], 0)

    def test_sweep_reads_stored_json_habit_logs(self) -> None:
        from src.agents.planner import xp as planner_xp

        log_dir = self.home / "today"
        log_dir.mkdir(parents=True, exist_ok=True)
        (log_dir / "habit_logs.json").write_text(
            json.dumps({"walk": {"2023-11-14": "done", "2023-11-15": "skipped"}}),
            encoding="utf-8",
        )
        result = planner_xp.sweep(now=NOW, utc_offset_secs=OFFSET)
        self.assertEqual(result["total_xp"], xp_store.XP_PER_HABIT)
        awards = xp_store.awards(db=self.db)
        sources = {row["source"] for row in awards}
        self.assertTrue(any(source.startswith("habit:walk:") for source in sources))
        store.habits_restore(planner_xp.stored_habit_logs())
        xp_store.seed({"kind": "pending"}, db=self.db)
        again = planner_xp.sweep(now=NOW, utc_offset_secs=OFFSET)
        self.assertEqual(again["total_xp"], result["total_xp"])

    def test_summary_does_not_run_the_pending_backfill(self) -> None:
        xp_store.seed({"kind": "pending"}, db=self.db)
        summary = xp_store.summary(now=NOW, utc_offset_secs=OFFSET, db=self.db)
        self.assertTrue(summary["pending_backfill"])
        awards = xp_store.awards(now=NOW, utc_offset_secs=OFFSET, db=self.db)
        self.assertEqual(awards, [])
        again = xp_store.summary(now=NOW, utc_offset_secs=OFFSET, db=self.db)
        self.assertTrue(again["pending_backfill"])

    def test_repeating_planner_event_awards_each_ended_occurrence(self) -> None:
        from src.agents.planner import calendar as cal
        from src.agents.planner import xp as planner_xp
        from src.agents.planner.calendar import Schedule
        from src.agents.planner.store import open_store

        store_obj = open_store()
        event = cal.create_event(
            store_obj,
            "Standup",
            Schedule(starts_at=NOW - 3 * 86_400.0, ends_at=NOW - 3 * 86_400.0 + 1_800.0),
            NOW,
        )
        cal.set_recurrence(store_obj, event, "FREQ=DAILY;COUNT=3", "schedule")
        result = planner_xp.sweep(now=NOW, utc_offset_secs=OFFSET)
        sources = {row["source"] for row in xp_store.awards(db=self.db)}
        occurrence_sources = {source for source in sources if source.startswith(f"event:{event}:")}
        self.assertEqual(len(occurrence_sources), 3)
        self.assertGreaterEqual(result["total_xp"], 3 * xp_store.XP_PER_TASK)
        again = planner_xp.sweep(now=NOW, utc_offset_secs=OFFSET)
        self.assertEqual(again["total_xp"], result["total_xp"])

    def test_gamification_stays_off_unless_preference_is_true(self) -> None:
        summary = xp_store.summary(now=NOW, utc_offset_secs=OFFSET, db=self.db)
        self.assertFalse(summary["enabled"])
        xp_store.seed(
            {"kind": "preference", "key": "gamification.enabled", "value": "true"},
            db=self.db,
        )
        enabled = xp_store.summary(now=NOW, utc_offset_secs=OFFSET, db=self.db)
        self.assertTrue(enabled["enabled"])
