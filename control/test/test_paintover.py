"""Hand-painted paintover: save/reload layers, refuse auto-fix, never rewrite the still."""

from __future__ import annotations

import hashlib
import json
import os
import tempfile
import unittest
from pathlib import Path

from src.dashboard import paintover
from src.server import routes
from src.shared.errors import JobError


def _write_still(path: Path) -> bytes:
    payload = b"still-bytes-for-paintover-test"
    path.write_bytes(payload)
    return payload


class PaintoverTests(unittest.TestCase):
    def setUp(self) -> None:
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self._old = os.environ.get("ROGUE_PLAY_DATA")
        os.environ["ROGUE_PLAY_DATA"] = self.tmp.name
        self.addCleanup(self._restore)
        self.still = Path(self.tmp.name) / "still.png"
        self.still_bytes = _write_still(self.still)
        self.still_hash = hashlib.sha256(self.still_bytes).hexdigest()

    def _restore(self) -> None:
        if self._old is None:
            os.environ.pop("ROGUE_PLAY_DATA", None)
        else:
            os.environ["ROGUE_PLAY_DATA"] = self._old

    def _assert_still_untouched(self) -> None:
        self.assertEqual(self.still.read_bytes(), self.still_bytes)
        self.assertEqual(hashlib.sha256(self.still.read_bytes()).hexdigest(), self.still_hash)

    def test_open_paint_save_and_reload_keep_layers(self) -> None:
        opened = paintover.open_still({
            "name": "hand",
            "still": str(self.still),
            "width": 8,
            "height": 6,
        })
        self.assertEqual(opened["still"], str(self.still))
        self.assertFalse(opened["still_rewritten"])
        self.assertEqual(len(opened["layers"]), 1)
        saved = paintover.save({
            "name": "hand",
            "painted_by": "cross",
            "still": str(self.still),
            "width": 8,
            "height": 6,
            "layers": [{
                "id": "layer-1",
                "name": "hands",
                "visible": True,
                "opacity": 1.0,
                "strokes": [{
                    "color": "#c04040",
                    "radius": 1,
                    "erase": False,
                    "points": [[1, 1], [4, 3]],
                }],
            }],
        })
        self.assertTrue(saved["ok"])
        self.assertFalse(saved["still_rewritten"])
        loaded = paintover.load("hand")
        self.assertEqual(loaded["painted_by"], "cross")
        self.assertEqual(loaded["layers"][0]["name"], "hands")
        self.assertEqual(loaded["layers"][0]["strokes"][0]["points"], [[1, 1], [4, 3]])
        disk = json.loads(Path(saved["path"]).read_text(encoding="utf-8"))
        self.assertNotIn("inpaint", disk)
        self.assertNotIn("auto_fix", disk)
        self._assert_still_untouched()

    def test_save_refuses_auto_fix(self) -> None:
        with self.assertRaises(JobError):
            paintover.save({
                "name": "bad",
                "painted_by": "cross",
                "still": str(self.still),
                "inpaint": True,
                "layers": [],
            })
        with self.assertRaises(JobError):
            paintover.save({
                "name": "bad",
                "painted_by": "agent",
                "still": str(self.still),
                "layers": [],
            })
        self._assert_still_untouched()

    def test_auto_fix_endpoints_are_refused(self) -> None:
        for kind, call in (
            ("inpaint", paintover.post_inpaint),
            ("heal", paintover.post_heal),
            ("auto-fix", paintover.post_auto_fix),
            ("rewrite", paintover.post_rewrite),
        ):
            with self.assertRaises(JobError) as raised:
                call(None)
            self.assertIn("refused", str(raised.exception))
            self.assertIn(kind, str(raised.exception))
        self._assert_still_untouched()

    def test_measure_does_not_rewrite_the_still(self) -> None:
        paintover.save({
            "name": "hand",
            "still": str(self.still),
            "width": 8,
            "height": 6,
            "layers": [{
                "id": "layer-1",
                "name": "paint",
                "strokes": [{
                    "color": "#c04040",
                    "radius": 0,
                    "points": [[1, 1], [2, 1]],
                }],
            }],
        })
        report = paintover.measure({"name": "hand"})
        self.assertEqual(report["layer_count"], 1)
        self.assertEqual(report["stroke_count"], 1)
        self.assertEqual(report["painted_pixels"], 2)
        self.assertIn("does not inpaint", report["hint"])
        self.assertFalse(report["still_rewritten"])
        self.assertNotIn("layers", report)
        loaded = paintover.load("hand")
        self.assertEqual(loaded["layers"][0]["strokes"][0]["points"], [[1, 1], [2, 1]])
        self._assert_still_untouched()

    def test_routes_are_registered(self) -> None:
        paths = {(row.method, row.path) for row in routes.ROUTES}
        self.assertIn(("GET", "/paintover"), paths)
        self.assertIn(("POST", "/paintover/open"), paths)
        self.assertIn(("POST", "/paintover/save"), paths)
        self.assertIn(("POST", "/paintover/measure"), paths)
        self.assertIn(("POST", "/paintover/inpaint"), paths)
        self.assertIn(("POST", "/paintover/heal"), paths)
        self.assertIn(("POST", "/paintover/auto-fix"), paths)
        self.assertIn(("POST", "/paintover/rewrite"), paths)
        self.assertTrue(routes.overseer_route("POST", "/paintover/save"))
        self.assertTrue(routes.overseer_route("POST", "/paintover/inpaint"))


if __name__ == "__main__":
    unittest.main()
