"""Tests for HITL-DASH hints, not solutions (#657)."""

from __future__ import annotations

import json
import os
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

from src.dashboard import hints
from src.shared.errors import JobError
from src.shared.request import Request

_ATTEMPT = "Cross wrote this change.\nfailing check: test_widget is red\n"
_REJECTED = "  keep me exactly\n\n"


def _blob(value: object) -> str:
    return json.dumps(value, sort_keys=True)


class HintsTests(unittest.TestCase):
    def setUp(self) -> None:
        self._tmp = tempfile.TemporaryDirectory()
        self.root = Path(self._tmp.name)
        self.data = self.root / "data"
        self.data.mkdir()
        self.env_patch = patch.dict(os.environ, {"ROGUE_PLAY_DATA": str(self.data)}, clear=False)
        self.env_patch.start()

    def tearDown(self) -> None:
        self.env_patch.stop()
        self._tmp.cleanup()

    def _mark_and_submit(self, attempt: str = _ATTEMPT) -> dict:
        hints.mark_item({"id": "issue-657", "title": "Hints, not solutions"})
        return hints.submit_attempt({"id": "issue-657", "attempt": attempt})

    def test_cross_can_mark_an_item_as_his(self) -> None:
        snap = hints.mark_item({"id": "issue-657", "title": "Hints, not solutions"})
        self.assertEqual(len(snap["items"]), 1)
        item = snap["items"][0]
        self.assertEqual(item["id"], "issue-657")
        self.assertEqual(item["marked_by"], "cross")
        self.assertEqual(item["status"], "marked")
        self.assertTrue(item["hint_hidden"])
        self.assertNotIn("hint", item)
        self.assertFalse(snap["patched"])

    def test_hint_stays_hidden_until_requested(self) -> None:
        self._mark_and_submit()
        hidden = hints.snapshot()["items"][0]
        self.assertTrue(hidden["hint_hidden"])
        self.assertFalse(hidden["hint_requested"])
        self.assertNotIn("hint", hidden)
        self.assertNotIn("A failing check is named", _blob(hidden))
        revealed = hints.request_hint({"id": "issue-657"})
        item = revealed["items"][0]
        self.assertTrue(item["hint_requested"])
        self.assertFalse(item["hint_hidden"])
        self.assertIn("hint", item)
        self.assertTrue(item["hint"])
        self.assertFalse(hints.contains_patch(item["hint"]))

    def test_review_contains_no_patch(self) -> None:
        planted = (
            "diff --git a/widget.py b/widget.py\n"
            "--- a/widget.py\n"
            "+++ b/widget.py\n"
            "@@ -1 +1 @@\n"
            "-old\n"
            "+new\n"
            "failing check: widget is red\n"
        )
        self._mark_and_submit(planted)
        snap = hints.request_review({"id": "issue-657"})
        item = snap["items"][0]
        self.assertTrue(item["review_requested"])
        review = item["review"]
        self.assertFalse(review["patched"])
        self.assertFalse(review["contains_patch"])
        self.assertGreaterEqual(review["finding_count"], 1)
        kinds = {row["kind"] for row in review["findings"]}
        self.assertIn("failing_check", kinds)
        self.assertIn("missing_test", kinds)
        review_blob = _blob(review)
        self.assertFalse(hints.contains_patch(review_blob))
        self.assertNotIn("diff --git", review_blob)
        self.assertNotIn("+++", review_blob)
        self.assertNotIn("---", review_blob)
        self.assertNotIn("@@", review_blob)
        self.assertEqual(item["attempt"], planted)
        self.assertFalse(snap["patched"])

    def test_rejected_attempt_is_returned_byte_identical(self) -> None:
        self._mark_and_submit(_REJECTED)
        result = hints.reject_attempt({"id": "issue-657"})
        self.assertTrue(result["rejected"])
        self.assertFalse(result["rewritten"])
        self.assertEqual(result["attempt"], _REJECTED)
        self.assertEqual(result["attempt"].encode("utf-8"), _REJECTED.encode("utf-8"))
        stored = hints.snapshot()["items"][0]
        self.assertEqual(stored["attempt"], _REJECTED)
        self.assertEqual(stored["status"], "rejected")

    def test_auto_fix_and_patch_endpoints_are_refused(self) -> None:
        self._mark_and_submit()
        for handler in (hints.post_patch, hints.post_autofix, hints.post_apply):
            with self.assertRaises(JobError) as raised:
                handler(Request(args=(), query={}, json={"id": "issue-657"}))
            self.assertEqual(raised.exception.status, 403)
            self.assertIn("never write the fix", str(raised.exception))
        with self.assertRaises(JobError) as raised:
            hints.submit_attempt({
                "id": "issue-657",
                "attempt": _ATTEMPT,
                "patch": "--- a/x\n+++ b/x\n",
            })
        self.assertEqual(raised.exception.status, 403)
        self.assertEqual(hints.snapshot()["items"][0]["attempt"], _ATTEMPT)

    def test_review_is_deterministic_and_local(self) -> None:
        first = hints.review_attempt(_ATTEMPT)
        second = hints.review_attempt(_ATTEMPT)
        self.assertEqual(first, second)
        self.assertFalse(hints.contains_patch(_blob(first)))

    def test_store_stays_under_data_root(self) -> None:
        self._mark_and_submit()
        store = (self.data / "dashboard" / "hints" / "store.json").resolve()
        self.assertTrue(store.is_file())
        self.assertTrue(str(store).startswith(str(self.data.resolve())))


if __name__ == "__main__":
    unittest.main()
