"""M-UX-30 (#60): findings cards, verdict citation, weekly review-time sums."""

from __future__ import annotations

import json
import os
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

from src.dashboard import dataset_aids
from src.dashboard.research.journals import append_row, parse_file
from src.dashboard.review.sets import warnings as set_warnings


_JOURNAL = """---
journal: mux30-dataset
title: Dataset verdict journal
pipeline: dataset
status: active
updated: 2026-12-30
---

# Dataset verdict journal

## Log

### 2026-12-30 · Verdict loop

Record Better, Same, Worse or Unsure after a single-field change.

| ID | Base | Shots | Change | DEV | EVAL | Verdict | Run |
| --- | --- | --- | --- | --- | --- | --- | --- |
"""


class DatasetAidsTests(unittest.TestCase):
    def setUp(self) -> None:
        self._tmp = tempfile.TemporaryDirectory()
        self.root = Path(self._tmp.name)
        self.data = self.root / "data"
        self.data.mkdir()
        self.repo = self.root / "repo"
        journals = self.repo / "docs" / "design" / "journals"
        journals.mkdir(parents=True)
        (journals / "mux30-dataset.md").write_text(_JOURNAL, encoding="utf-8")
        self.env_patch = patch.dict(os.environ, {"ROGUE_PLAY_DATA": str(self.data)}, clear=False)
        self.env_patch.start()

    def tearDown(self) -> None:
        self.env_patch.stop()
        self._tmp.cleanup()

    def test_cards_match_server_warnings_exactly(self) -> None:
        sets = self.data / "dashboard" / "sets" / "demo"
        (sets / "inbox").mkdir(parents=True)
        (sets / "kept").mkdir()
        (sets / "rejected").mkdir()
        (sets / "meta").mkdir()
        (sets / "set.json").write_text(
            json.dumps({"id": "demo", "name": "demo", "created": "2026-12-30T00:00:00Z"}),
            encoding="utf-8",
        )
        png = (
            b"\x89PNG\r\n\x1a\n\x00\x00\x00\rIHDR\x00\x00\x00\x01\x00\x00\x00\x01"
            b"\x08\x02\x00\x00\x00\x90wS\xde\x00\x00\x00\x0cIDATx\x9cc\xf8\xcf"
            b"\xc0\x00\x00\x00\x03\x00\x01\x00\x05\xfe\xd4\xef\x00\x00\x00\x00IEND\xaeB`\x82"
        )
        (sets / "inbox" / "blank.png").write_bytes(png)
        (sets / "meta" / "blank.json").write_text(
            json.dumps({"caption": "", "tags": [], "sha256": "abc", "width": 1, "height": 1}),
            encoding="utf-8",
        )
        payload = set_warnings("demo")
        cards = dataset_aids.finding_cards(payload["warnings"])
        self.assertEqual(len(cards), len(payload["warnings"]))
        for card, warning in zip(cards, payload["warnings"]):
            self.assertEqual(card["image"], warning["image"])
            self.assertEqual(card["bucket"], warning["bucket"])
            self.assertEqual(card["code"], warning["code"])
            self.assertEqual(card["message"], warning["message"])
            if warning["image"]:
                self.assertEqual(card["action"], "select")
            else:
                self.assertEqual(card["action"], "")

    def test_verdict_history_is_cited_in_a_journal_row(self) -> None:
        store = self.data / "dashboard" / "dataset"
        store.mkdir(parents=True)
        rows = [
            {"id": "v1", "asset": "demo", "field": "caption", "old_value": "a",
             "new_value": "b", "expected_effect": "clearer", "verdict": "Same",
             "recorded_at": "2026-12-30T10:00:00Z"},
            {"id": "v2", "asset": "demo", "field": "caption", "old_value": "b",
             "new_value": "c", "expected_effect": "clearer", "verdict": "Same",
             "recorded_at": "2026-12-30T10:05:00Z"},
        ]
        (store / "verdicts.jsonl").write_text(
            "".join(json.dumps(row) + "\n" for row in rows), encoding="utf-8")
        history = dataset_aids.load_verdicts(self.data)
        self.assertEqual(len(history), 2)
        hint = dataset_aids.structural_suggestion(history, "caption")
        self.assertIsNotNone(hint)
        citation = dataset_aids.verdict_history_citation(history)
        self.assertIn("caption=Same", citation)
        append_row("mux30-dataset", {
            "id": "mux30-1",
            "base": "dataset",
            "shots": "1",
            "change": citation,
            "dev": "—",
            "eval": "—",
            "verdict": "pending",
            "run": "—",
        }, repo=self.repo)
        parsed = parse_file(self.repo / "docs" / "design" / "journals" / "mux30-dataset.md", self.repo)
        cited = [row for session in parsed["sessions"] for row in session["rows"]
                 if citation in row["change"]]
        self.assertEqual(len(cited), 1)
        self.assertEqual(cited[0]["id"], "mux30-1")

    def test_review_time_per_asset_can_be_summed_for_a_week(self) -> None:
        store = self.data / "dashboard" / "dataset"
        store.mkdir(parents=True)
        spans = [
            {"asset": "a.png", "started_at": "2026-12-28T10:00:00Z",
             "ended_at": "2026-12-28T10:00:05Z", "duration_ms": 5000},
            {"asset": "a.png", "started_at": "2026-12-30T11:00:00Z",
             "ended_at": "2026-12-30T11:00:02Z", "duration_ms": 2000},
            {"asset": "a.png", "started_at": "2026-12-01T11:00:00Z",
             "ended_at": "2026-12-01T11:00:09Z", "duration_ms": 9000},
            {"asset": "b.png", "started_at": "2026-12-29T09:00:00Z",
             "ended_at": "2026-12-29T09:00:01Z", "duration_ms": 1000},
        ]
        (store / "review_time.jsonl").write_text(
            "".join(json.dumps(row) + "\n" for row in spans), encoding="utf-8")
        sums = dataset_aids.sum_review_ms_for_week(
            dataset_aids.load_review_spans(self.data), "2026-12-30")
        self.assertEqual(sums["a.png"], 7000)
        self.assertEqual(sums["b.png"], 1000)


if __name__ == "__main__":
    unittest.main()
