"""HTTP routes for the planner XP award log."""

from __future__ import annotations

import os
import unittest
import uuid
from pathlib import Path

from src.agents.planner.store import reset_stores
from src.agents.routes import ANY, OVERSEER
from src.agents.routes import xp as family
from src.knowledge import store
from src.shared.errors import JobError

from support import ServerCase

SCRATCH = Path.home() / "RoguePlay-Data" / "agent-scratch" / "grok-sm-xp"
NOW = 1_700_000_000.0


def _worker_ready() -> bool:
    try:
        store.status(db=":memory:")
    except (JobError, OSError):
        return False
    return True


class RowTest(unittest.TestCase):
    def test_reads_are_get_and_actions_are_post(self) -> None:
        rows = [(row.method, row.path, row.role) for row in family.ROUTES]
        self.assertIn(("GET", "/ca/xp", ANY), rows)
        self.assertIn(("GET", "/ca/xp/awards", ANY), rows)
        self.assertIn(("POST", "/ca/xp/sweep", OVERSEER), rows)
        self.assertIn(("POST", "/ca/xp/backfill", OVERSEER), rows)
        self.assertFalse(
            any(method == "GET" and path.endswith("/sweep") for method, path, _ in rows)
        )


@unittest.skipUnless(_worker_ready(), "knowledge worker is not available")
class XpRouteTest(ServerCase):
    def setUp(self) -> None:
        super().setUp()
        SCRATCH.mkdir(parents=True, exist_ok=True)
        isolated = SCRATCH / f"routes-{uuid.uuid4().hex}"
        isolated.mkdir(parents=True, exist_ok=True)
        self.home = isolated
        os.environ["CA_HOME"] = str(isolated)
        reset_stores()
        self.start()

    def tearDown(self) -> None:
        reset_stores()
        super().tearDown()

    def call_xp(self, method: str, path: str, body=None):
        return self.call(method, path, body, timeout=60.0)

    def test_completed_task_sweep_is_idempotent_and_keeps_award(self) -> None:
        status, _, created = self.call_xp(
            "POST", "/ca/planner/items", {"kind": "task", "title": "Write", "now": NOW}
        )
        self.assertEqual(status, 200, created)
        task_id = created["id"]
        status, _, done = self.call_xp(
            "POST",
            f"/ca/planner/items/{task_id}/status",
            {"status": "done", "now": NOW + 1.0},
        )
        self.assertEqual(status, 200, done)
        status, _, swept = self.call_xp("POST", "/ca/xp/sweep", {"now": NOW + 2.0})
        self.assertEqual(status, 200, swept)
        self.assertEqual(swept["total_xp"], 25)
        status, _, again = self.call_xp("POST", "/ca/xp/sweep", {"now": NOW + 3.0})
        self.assertEqual(status, 200, again)
        self.assertEqual(again["total_xp"], 25)
        status, _, reopened = self.call_xp(
            "POST",
            f"/ca/planner/items/{task_id}/status",
            {"status": "todo", "now": NOW + 4.0},
        )
        self.assertEqual(status, 200, reopened)
        status, _, kept = self.call_xp("GET", "/ca/xp?now=%s" % (NOW + 5.0))
        self.assertEqual(status, 200, kept)
        self.assertEqual(kept["total_xp"], 25)
        status, _, awards = self.call_xp("GET", "/ca/xp/awards")
        self.assertEqual(status, 200, awards)
        self.assertEqual(len(awards), 1)
        self.assertEqual(awards[0]["source"], f"task:{task_id}")

    def test_get_sweep_is_not_an_action(self) -> None:
        status, _, payload = self.call_xp("GET", "/ca/xp/sweep")
        self.assertIn(status, {404, 405}, payload)

    def test_get_summary_does_not_run_backfill(self) -> None:
        from src.knowledge import xp as xp_store

        xp_store.seed({"kind": "pending"})
        status, _, summary = self.call_xp("GET", "/ca/xp")
        self.assertEqual(status, 200, summary)
        self.assertTrue(summary["pending_backfill"])
        status, _, awards = self.call_xp("GET", "/ca/xp/awards")
        self.assertEqual(status, 200, awards)
        status, _, again = self.call_xp("GET", "/ca/xp")
        self.assertEqual(status, 200, again)
        self.assertTrue(again["pending_backfill"])

    def test_backfill_route_clears_pending_marker(self) -> None:
        status, _, first = self.call_xp("POST", "/ca/xp/backfill", {"now": NOW})
        self.assertEqual(status, 200, first)
        status, _, summary = self.call_xp("GET", "/ca/xp")
        self.assertEqual(status, 200, summary)
        self.assertFalse(summary["pending_backfill"])
        status, _, second = self.call_xp("POST", "/ca/xp/backfill", {"now": NOW})
        self.assertEqual(status, 200, second)
        self.assertFalse(second["ran"])
