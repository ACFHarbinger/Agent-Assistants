"""Weekly metrics report over local telemetry and the ledger."""

from __future__ import annotations

import os
import tempfile
import unittest
from unittest.mock import patch

from src.dashboard.overseer.economy import add_entry
from src.metrics.report import weekly_report


class MetricsTests(unittest.TestCase):
    def setUp(self) -> None:
        self._tmp = tempfile.TemporaryDirectory()
        self._old = os.environ.get("ROGUE_PLAY_DATA")
        os.environ["ROGUE_PLAY_DATA"] = self._tmp.name

    def tearDown(self) -> None:
        if self._old is None:
            os.environ.pop("ROGUE_PLAY_DATA", None)
        else:
            os.environ["ROGUE_PLAY_DATA"] = self._old
        self._tmp.cleanup()

    def test_empty_report_then_a_recorded_cost(self) -> None:
        report = weekly_report()
        self.assertEqual(report["ledger"]["gross_cents"], 0)
        self.assertEqual(report["telemetry"]["runs"], 0)
        self.assertIn("Steamworks", report["disclaimer"])
        self.assertIn("Telemetry", report["markdown"])
        add_entry(
            sku="steam_direct",
            kind="cost",
            date="2026-11-06",
            units=1,
            price_cents=10000,
            note="partner fee",
        )
        report = weekly_report()
        self.assertEqual(report["ledger"]["cost_cents"], 10000)
        self.assertEqual(report["ledger"]["net_cents"], -10000)

    def test_non_numeric_telemetry_and_ledger_fields_stay_zero(self) -> None:
        telemetry = {
            "runs": "nope",
            "wins": ["x"],
            "losses": {"n": 1},
            "events": object(),
            "win_rate": "bad",
            "source": "fixture",
        }
        ledger = {
            "gross_cents": "bad",
            "cost_cents": None,
            "net_cents": "also-bad",
            "entries": [],
        }
        with patch("src.metrics.report.current_report", return_value=telemetry), patch(
            "src.metrics.report.summary", return_value=ledger
        ):
            report = weekly_report()
        self.assertEqual(report["telemetry"]["runs"], 0)
        self.assertEqual(report["telemetry"]["wins"], 0)
        self.assertEqual(report["telemetry"]["losses"], 0)
        self.assertEqual(report["telemetry"]["events"], 0)
        self.assertIsNone(report["telemetry"]["win_rate"])
        self.assertIn("win_rate: none", report["markdown"])
        self.assertEqual(report["ledger"]["gross_cents"], 0)
        self.assertEqual(report["ledger"]["cost_cents"], 0)
        self.assertEqual(report["ledger"]["net_cents"], 0)
        self.assertIn("runs: 0", report["markdown"])

    def test_numeric_strings_and_empty_fields_still_count(self) -> None:
        telemetry = {"runs": "3", "wins": "1", "losses": "", "events": None, "source": "fixture"}
        ledger = {"gross_cents": "250", "cost_cents": 50, "net_cents": 200, "entries": [{}]}
        with patch("src.metrics.report.current_report", return_value=telemetry), patch(
            "src.metrics.report.summary", return_value=ledger
        ):
            report = weekly_report()
        self.assertEqual(report["telemetry"]["runs"], 3)
        self.assertEqual(report["telemetry"]["wins"], 1)
        self.assertEqual(report["telemetry"]["losses"], 0)
        self.assertEqual(report["telemetry"]["events"], 0)
        self.assertEqual(report["ledger"]["gross_cents"], 250)
        self.assertEqual(report["ledger"]["entries"], 1)


if __name__ == "__main__":
    unittest.main()
