"""Bulk review writes, replay and undo for M-UX-07 (#541)."""

from __future__ import annotations

import os
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

from src.dashboard.review import media
from src.shared.errors import JobError


class ReviewBulkTests(unittest.TestCase):
    def setUp(self) -> None:
        self._tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self._tmp.cleanup)
        base = Path(self._tmp.name)
        self.ui = base / "ui"
        (self.ui / "icons").mkdir(parents=True)
        (self.ui / "icons" / "a.png").write_bytes(b"\x89PNG\r\n\x1a\na")
        (self.ui / "icons" / "b.png").write_bytes(b"\x89PNG\r\n\x1a\nb")
        env = patch.dict(os.environ, {
            "ROGUE_PLAY_DATA": str(base / "data"),
            "ROGUE_PLAY_HOT": str(base / "hot"),
            "ROGUE_PLAY_MEDIA_UI": str(self.ui),
            "ROGUE_PLAY_MEDIA_CLIPS": str(base / "missing-clips"),
            "ROGUE_PLAY_MEDIA_MODELS": str(base / "missing-models"),
            "ROGUE_PLAY_MEDIA_CONCEPTS": str(base / "missing-concepts"),
            "ROGUE_PLAY_MEDIA_ART_MODELS": str(base / "missing-art"),
            "ROGUE_PLAY_MEDIA_OUTFITS": str(base / "outfits"),
            "ROGUE_PLAY_MEDIA_IGP": "/nonexistent/igp",
        })
        env.start()
        self.addCleanup(env.stop)

    def test_replay_of_the_same_op_id_does_not_append_again(self):
        first = media.save_verdict("ui", "icons/a.png", "keep", "", False, op_id="bulk-1:a")
        again = media.save_verdict("ui", "icons/a.png", "keep", "", False, op_id="bulk-1:a")
        self.assertEqual(first["op_id"], "bulk-1:a")
        self.assertEqual(again["ts"], first["ts"])
        lines = media._log().read_text(encoding="utf-8").splitlines()
        self.assertEqual(len(lines), 1)
        latest = media.latest_verdicts("ui")["verdicts"]
        self.assertEqual(latest[0]["verdict"], "keep")

    def test_undo_restores_the_earlier_verdict(self):
        media.save_verdict("ui", "icons/a.png", "maybe", "hold", False)
        media.save_verdict("ui", "icons/a.png", "keep", "", False, op_id="bulk-2:a")
        restored = media.undo_verdict("ui", "icons/a.png", None, "bulk-2:a", "bulk-2:undo:a")
        self.assertEqual(restored["verdict"], "maybe")
        self.assertEqual(restored["note"], "hold")
        latest = media.latest_verdicts("ui")["verdicts"][0]
        self.assertEqual((latest["verdict"], latest["note"]), ("maybe", "hold"))

    def test_undo_of_a_first_rating_clears_the_item(self):
        media.save_verdict("ui", "icons/b.png", "reject", "", False, op_id="bulk-3:b")
        cleared = media.undo_verdict("ui", "icons/b.png", None, "bulk-3:b", "bulk-3:undo:b")
        self.assertTrue(cleared["cleared"])
        self.assertEqual(media.latest_verdicts("ui")["verdicts"], [])
        listing = media.list_dir("ui", "icons")
        row = next(item for item in listing["files"] if item["name"] == "b.png")
        self.assertFalse(row["reviewed"])

    def test_undo_reports_a_conflict_and_keeps_the_later_verdict(self):
        media.save_verdict("ui", "icons/a.png", "keep", "", False, op_id="bulk-4:a")
        media.save_verdict("ui", "icons/a.png", "reject", "later", False, op_id="other")
        with self.assertRaises(JobError) as ctx:
            media.undo_verdict("ui", "icons/a.png", None, "bulk-4:a", "bulk-4:undo:a")
        self.assertEqual(ctx.exception.status, 409)
        latest = media.latest_verdicts("ui")["verdicts"][0]
        self.assertEqual((latest["verdict"], latest["note"]), ("reject", "later"))

    def test_replay_after_undo_does_not_lose_the_restored_verdict(self):
        media.save_verdict("ui", "icons/a.png", "maybe", "hold", False)
        media.save_verdict("ui", "icons/a.png", "keep", "", False, op_id="bulk-5:a")
        media.undo_verdict("ui", "icons/a.png", None, "bulk-5:a", "bulk-5:undo:a")
        with self.assertRaises(JobError) as ctx:
            media.save_verdict("ui", "icons/a.png", "keep", "", False, op_id="bulk-5:a")
        self.assertEqual(ctx.exception.status, 409)
        latest = media.latest_verdicts("ui")["verdicts"][0]
        self.assertEqual((latest["verdict"], latest["note"]), ("maybe", "hold"))
        lines = media._log().read_text(encoding="utf-8").splitlines()
        self.assertEqual(len(lines), 3)
