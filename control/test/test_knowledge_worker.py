"""The knowledge worker stub: ping, schema dir, reserved Cozo run."""

from __future__ import annotations

import unittest

from src.agents.workers.knowledge import HANDLERS, ping, schema_dir
from src.shared.errors import JobError


class KnowledgeWorkerTest(unittest.TestCase):
    def test_ping_reports_memory_engine_without_pycozo(self) -> None:
        result = ping(None)
        self.assertIn(result["engine"], ("memory", "cozo-embedded"))
        self.assertIsInstance(result["available"], bool)
        if not result["available"]:
            self.assertIn("pycozo", result["reason"])

    def test_schema_dir_lists_migrated_cozo_files(self) -> None:
        listed = HANDLERS["schema_dir"](None)
        self.assertTrue(schema_dir().is_dir())
        for name in (
            "002_planner.cozo",
            "003_recurrence_habits.cozo",
            "005_planner_extensions.cozo",
            "012_occurrence_history.cozo",
            "021_review.cozo",
        ):
            self.assertIn(name, listed["files"])

    def test_run_is_not_wired(self) -> None:
        with self.assertRaises(JobError) as caught:
            HANDLERS["run"](None)
        self.assertEqual(caught.exception.status, 501)


if __name__ == "__main__":
    unittest.main()
