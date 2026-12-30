"""Stage-manifest alignment gate, cached/unsampled marks, and run cursor (#556)."""

from __future__ import annotations

import ast
import unittest
from pathlib import Path

from src.dashboard.stage_manifest import (
    CODEX_MAPPED,
    CODEX_SOURCE,
    RunCursorStore,
    alignment_test,
    check_codex_fixture,
    map_source_to_dest,
    mark_interval,
    mark_node,
    overlay_mode,
    parse_coords,
    project_manifest,
)

CONTROL_SRC = Path(__file__).resolve().parents[1] / "src" / "dashboard" / "stage_manifest.py"


def _aligned(**overrides):
    raw = {
        "width": 256,
        "height": 256,
        "convention": "edge",
        "crop_x": 100,
        "crop_y": 40,
        "crop_w": 80,
        "crop_h": 80,
        "scale": 0.5,
        "pad_left": 3,
        "pad_top": 1,
        "pad_right": 7,
        "pad_bottom": 5,
        "parent_hash": "abc",
    }
    raw.update(overrides)
    return parse_coords(raw)


class StageManifestControlTests(unittest.TestCase):
    def test_codex_fixture(self):
        result = check_codex_fixture()
        self.assertTrue(result["ok"], result["reason"])
        bare = _aligned(pad_left=0, pad_top=0, pad_right=0, pad_bottom=0)
        self.assertEqual(map_source_to_dest(CODEX_SOURCE[0], CODEX_SOURCE[1], bare), CODEX_MAPPED)

    def test_overlay_gate(self):
        good = _aligned()
        missing = _aligned(scale=None, has_transform=False)
        self.assertTrue(alignment_test(good)["ok"])
        self.assertFalse(alignment_test(missing)["ok"])
        self.assertEqual(overlay_mode(good, good), "overlay")
        self.assertEqual(overlay_mode(good, missing), "separate")

    def test_cached_and_unsampled(self):
        cached = mark_node({"stage_id": "c", "cached": True, "start_ms": 0, "end_ms": 0})
        self.assertEqual(cached["mark"], "cached")
        self.assertIsNone(cached["duration_ms"])
        short = {
            "stage_id": "s",
            "cached": False,
            "start_ms": 120,
            "end_ms": 160,
        }
        marked = mark_interval(short, [{"t_ms": 0}, {"t_ms": 100}, {"t_ms": 200}])
        self.assertEqual(marked["duration_ms"], 40.0)
        self.assertEqual(marked["sample_count"], 0)
        self.assertEqual(marked["sample_mark"], "unsampled")

    def test_cursor_updates_every_view_of_the_run(self):
        store = RunCursorStore()
        store.open_view("run-a", "left")
        store.open_view("run-a", "right")
        store.open_view("run-b", "left")
        store.move("run-a", 155.0)
        self.assertEqual(store.view_times("run-a"), {"left": 155.0, "right": 155.0})
        self.assertEqual(store.cursor("run-b"), 0.0)

    def test_project_manifest_per_pipeline(self):
        for pipeline in ("generation", "stitch", "3d"):
            projected = project_manifest(
                {
                    "run_id": pipeline,
                    "pipeline": pipeline,
                    "stages": [
                        {"stage_id": "a", "coords": _aligned()},
                        {"stage_id": "b", "coords": _aligned()},
                    ],
                },
                samples=[{"t_ms": 0}, {"t_ms": 100}, {"t_ms": 200}],
            )
            self.assertEqual(projected["overlay_mode"], "overlay")
            self.assertTrue(projected["codex_alignment"]["ok"])

    def test_failed_alignment_projects_separate_views(self):
        projected = project_manifest(
            {
                "run_id": "r",
                "pipeline": "stitch",
                "stages": [
                    {"stage_id": "a", "coords": _aligned()},
                    {"stage_id": "b", "coords": {"width": 10, "height": 10, "has_transform": False}},
                ],
            }
        )
        self.assertEqual(projected["overlay_mode"], "separate")

    def test_control_module_does_not_import_pipeline(self):
        tree = ast.parse(CONTROL_SRC.read_text(encoding="utf-8"))
        for node in ast.walk(tree):
            if isinstance(node, ast.Import):
                names = [alias.name for alias in node.names]
            elif isinstance(node, ast.ImportFrom):
                names = [node.module or ""]
            else:
                continue
            for name in names:
                self.assertFalse(name.startswith("pipeline"), name)


if __name__ == "__main__":
    unittest.main()
