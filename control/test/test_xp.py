"""XP award log: award, idempotent source, daily cap, no-loss, and backfill."""

from __future__ import annotations

import json
import os
import unittest
import uuid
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
        second = xp_store.backfill(now=NOW, utc_offset_secs=OFFSET, db=self.db)
        self.assertFalse(second["ran"])
        again = xp_store.summary(now=NOW, utc_offset_secs=OFFSET, db=self.db)
        self.assertEqual(again["total_xp"], expected)
        self.assertFalse(again["pending_backfill"])

    def test_sweep_reads_stored_json_habit_logs(self) -> None:
        from src.agents.planner import xp as planner_xp

        log_dir = self.home / "today"
        log_dir.mkdir(parents=True, exist_ok=True)
        (log_dir / "habit_logs.json").write_text(
            json.dumps({"walk": {"2023-11-14": "done", "2023-11-15": "skipped"}}),
            encoding="utf-8",
        )
        result = planner_xp.sweep(now=NOW, utc_offset_secs=OFFSET)
        self.assertGreaterEqual(result["total_xp"], xp_store.XP_PER_HABIT)
        awards = xp_store.awards(db=self.db)
        sources = {row["source"] for row in awards}
        self.assertTrue(any(source.startswith("habit:walk:") for source in sources))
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
