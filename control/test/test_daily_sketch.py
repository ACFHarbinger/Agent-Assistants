"""Daily sketch: Cross saves his own drawing; empty days stay empty (#655)."""

from __future__ import annotations

import json
import os
import struct
import tempfile
import unittest
import zlib
from pathlib import Path
from unittest.mock import patch

from src.dashboard import daily_sketch
from src.shared.errors import JobError
from src.shared.request import Request


def _png(width: int = 2, height: int = 2, rgb: tuple[int, int, int] = (20, 20, 20)) -> bytes:
    def chunk(tag: bytes, data: bytes) -> bytes:
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)

    raw = b"".join(b"\x00" + bytes(rgb) * width for _ in range(height))
    return (
        b"\x89PNG\r\n\x1a\n"
        + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0))
        + chunk(b"IDAT", zlib.compress(raw, 9))
        + chunk(b"IEND", b"")
    )


class DailySketchTests(unittest.TestCase):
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

    def test_empty_day_stays_empty_and_writes_nothing(self) -> None:
        snap = daily_sketch.snapshot({"date": ["2026-12-30"]})
        self.assertEqual(snap["gallery"], [])
        self.assertFalse(snap["day"]["saved"])
        self.assertEqual(snap["day"]["prompt"], daily_sketch.prompt_for("2026-12-30"))
        self.assertEqual(snap["timer_seconds"], daily_sketch.TIMER_SECONDS)
        self.assertFalse(snap["generated"])
        self.assertFalse(snap["filled_by_agent"])
        self.assertNotIn("saved_at", snap["day"])
        folder = self.data / "dashboard" / "daily_sketch"
        self.assertFalse(folder.exists())

    def test_cross_can_open_prompt_save_drawing_and_see_gallery(self) -> None:
        first = daily_sketch.snapshot({"date": ["2026-12-29"]})
        self.assertTrue(first["day"]["prompt"])
        drawing = _png()
        saved = daily_sketch.save_png(drawing, {"date": ["2026-12-29"]})
        self.assertTrue(saved["day"]["saved"])
        self.assertEqual(saved["day"]["drawn_by"], "cross")
        self.assertEqual(len(saved["gallery"]), 1)
        self.assertEqual(saved["gallery"][0]["date"], "2026-12-29")
        raw, ctype = daily_sketch.image_bytes({"date": ["2026-12-29"]})
        self.assertEqual(ctype, "image/png")
        self.assertEqual(raw, drawing)
        later = daily_sketch.snapshot({"date": ["2026-12-30"]})
        self.assertFalse(later["day"]["saved"])
        self.assertEqual([row["date"] for row in later["gallery"]], ["2026-12-29"])

    def test_gallery_lists_only_saved_drawings(self) -> None:
        daily_sketch.save_png(_png(rgb=(10, 20, 30)), {"date": ["2026-12-28"]})
        daily_sketch.save_png(_png(rgb=(40, 50, 60)), {"date": ["2026-12-30"]})
        snap = daily_sketch.snapshot({"date": ["2026-12-29"]})
        self.assertEqual([row["date"] for row in snap["gallery"]], ["2026-12-28", "2026-12-30"])
        self.assertFalse(snap["day"]["saved"])
        with self.assertRaises(JobError):
            daily_sketch.image_bytes({"date": ["2026-12-29"]})

    def test_generate_and_fill_are_refused(self) -> None:
        with self.assertRaises(JobError):
            daily_sketch.refuse_generate({"generate": True})
        with self.assertRaises(JobError):
            daily_sketch.save_png(_png(), {"date": ["2026-12-30"], "generate": ["1"]})
        with self.assertRaises(JobError):
            daily_sketch.save_png(_png(), {"date": ["2026-12-30"], "drawn_by": ["agent"]})
        with self.assertRaises(JobError):
            daily_sketch.post_generate(Request((), {}, {"autocomplete": "lines"}))
        self.assertEqual(daily_sketch.snapshot({"date": ["2026-12-30"]})["gallery"], [])
        self.assertFalse((self.data / "dashboard" / "daily_sketch").exists())

    def test_store_stays_under_the_isolated_data_root(self) -> None:
        daily_sketch.save_png(_png(), {"date": ["2026-12-30"]})
        folder = (self.data / "dashboard" / "daily_sketch").resolve()
        self.assertTrue(str(folder).startswith(str(self.data.resolve())))
        index = json.loads((folder / "index.json").read_text(encoding="utf-8"))
        self.assertEqual(index["schema"], "rp-daily-sketch@1")
        self.assertIn("2026-12-30", index["days"])
        real = Path.home() / "RoguePlay-Data" / "dashboard" / "daily_sketch"
        self.assertNotEqual(folder, real.resolve() if real.exists() else real)


if __name__ == "__main__":
    unittest.main()
