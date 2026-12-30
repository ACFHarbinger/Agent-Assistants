"""Manual stitch repair: save a hand-placed seam/mask, refuse auto-place, measure only."""

from __future__ import annotations

import json
import os
import tempfile
import unittest
from pathlib import Path

from src.dashboard import stitch_repair
from src.server import routes
from src.shared.errors import JobError


class StitchRepairTests(unittest.TestCase):
    def setUp(self) -> None:
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self._old = os.environ.get("ROGUE_PLAY_DATA")
        os.environ["ROGUE_PLAY_DATA"] = self.tmp.name
        self.addCleanup(self._restore)

    def _restore(self) -> None:
        if self._old is None:
            os.environ.pop("ROGUE_PLAY_DATA", None)
        else:
            os.environ["ROGUE_PLAY_DATA"] = self._old

    def test_save_and_reload_hand_placement(self) -> None:
        saved = stitch_repair.save({
            "name": "hand",
            "placed_by": "human",
            "width": 8,
            "height": 6,
            "seam": [[1, 1], [4, 5]],
            "mask": {"width": 8, "height": 6, "runs": [[2, 1, 3]]},
        })
        self.assertTrue(saved["ok"])
        loaded = stitch_repair.load("hand")
        self.assertEqual(loaded["placed_by"], "human")
        self.assertEqual(loaded["seam"], [[1, 1], [4, 5]])
        self.assertEqual(loaded["mask"]["runs"], [[2, 1, 3]])
        path = Path(saved["path"])
        self.assertTrue(path.is_file())
        disk = json.loads(path.read_text(encoding="utf-8"))
        self.assertNotIn("auto_seam", disk)
        self.assertNotIn("suggested_seam", disk)

    def test_save_refuses_auto_place(self) -> None:
        with self.assertRaises(JobError):
            stitch_repair.save({
                "name": "bad",
                "placed_by": "human",
                "auto_seam": [[0, 0], [3, 3]],
            })
        with self.assertRaises(JobError):
            stitch_repair.save({
                "name": "bad",
                "placed_by": "solver",
                "seam": [[0, 0], [3, 3]],
            })

    def test_measure_does_not_place_a_seam(self) -> None:
        stitch_repair.save({
            "name": "hand",
            "seam": [[0, 0], [3, 4]],
            "mask": {"width": 4, "height": 4, "runs": [[1, 0, 1]]},
        })
        report = stitch_repair.measure({"name": "hand"})
        self.assertEqual(report["seam_points"], 2)
        self.assertAlmostEqual(report["seam_length_px"], 5.0)
        self.assertEqual(report["mask_pixels"], 2)
        self.assertIn("does not place a seam", report["hint"])
        self.assertNotIn("seam", report)
        self.assertNotIn("suggested_seam", report)
        self.assertNotIn("auto_seam", report)
        loaded = stitch_repair.load("hand")
        self.assertEqual(loaded["seam"], [[0, 0], [3, 4]])

    def test_routes_are_registered(self) -> None:
        paths = {(row.method, row.path) for row in routes.ROUTES}
        self.assertIn(("GET", "/stitch-repair"), paths)
        self.assertIn(("POST", "/stitch-repair/save"), paths)
        self.assertIn(("POST", "/stitch-repair/measure"), paths)
        self.assertTrue(routes.overseer_route("POST", "/stitch-repair/save"))
