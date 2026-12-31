"""Stage-manifest alignment gate, cached/unsampled marks, run cursor, and HTTP routes (#556)."""

from __future__ import annotations

import ast
import json
import os
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

from src.dashboard.stage_manifest import (
    CODEX_MAPPED,
    CODEX_SOURCE,
    RunCursorStore,
    alignment_test,
    check_codex_fixture,
    get_manifest,
    get_preview,
    map_source_to_dest,
    mark_interval,
    mark_node,
    overlay_mode,
    parse_coords,
    project_manifest,
)
from src.server import routes
from src.shared.errors import JobError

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

    def test_grids_and_parents_must_match_even_if_both_individually_align(self):
        for mismatch in (
            {"parent_hash": "different"}, {"parent_hash": ""}, {"width": 128},
            {"crop_x": 101}, {"crop_h": 81}, {"convention": "pixel_center"},
            {"scale": 1.0}, {"pad_bottom": 0},
        ):
            with self.subTest(mismatch=mismatch):
                other = _aligned(**mismatch)
                self.assertTrue(alignment_test(other)["ok"])
                self.assertEqual(overlay_mode(_aligned(), other), "separate")
        full = {"width": 32, "height": 32, "scale": 1}
        self.assertEqual(overlay_mode(full, {**full, "crop": [0, 0, 32, 32]}), "overlay")

    def test_invalid_transforms_fail_after_normalization(self):
        for invalid in (
            {"scale": -1}, {"scale": True}, {"scale": float("inf")}, {"scale": 1e308},
            {"crop_x": float("nan")}, {"crop_w": 0}, {"crop_h": -1}, {"width": False},
            {"pad_left": -1}, {"pad_top": 2.5}, {"pad_right": 2**32},
            {"convention": "unknown"}, {"padding": [1, 0]}, {"crop": [0, 0, "x", 10]},
            {"has_transform": "false"},
        ):
            with self.subTest(invalid=invalid):
                self.assertFalse(alignment_test(_aligned(**invalid))["ok"])
        with self.assertRaises(ValueError):
            map_source_to_dest(1, 1, _aligned(scale=-1))

    def test_invalid_or_reversed_intervals_have_no_samples(self):
        for start in (-1, 12, float("nan"), float("inf"), True, "2", 10**400):
            with self.subTest(start=start):
                marked = mark_interval({"start_ms": start, "end_ms": 10}, [{"t_ms": 3}])
                self.assertEqual(marked["mark"], "incomplete")
                self.assertIsNone(marked["duration_ms"])
                self.assertIsNone(marked["sample_mark"])
                self.assertEqual(marked["sample_count"], 0)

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
        store.move("run-a", float("nan"))
        store.move("run-a", -1)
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


# 1x1 RGB PNG.
_PNG = (
    b"\x89PNG\r\n\x1a\n\x00\x00\x00\rIHDR\x00\x00\x00\x01\x00\x00\x00\x01"
    b"\x08\x02\x00\x00\x00\x90wS\xde\x00\x00\x00\x0cIDATx\x9cc\xf8\xcf"
    b"\xc0\x00\x00\x03\x01\x01\x00\xc9\xfe\x92\xef\x00\x00\x00\x00IEND\xaeB`\x82"
)


def _aligned_stage(stage_id: str, preview: str, **extra):
    row = {
        "stage_id": stage_id,
        "preview": preview,
        "coords": {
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
        },
    }
    row.update(extra)
    return row


class StageManifestRouteTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = Path(self.tmp.name)
        self.env = patch.dict(os.environ, {"ROGUE_PLAY_RESEARCH_RUNS": str(self.root)})
        self.env.start()
        self.addCleanup(self.env.stop)

    def _write_run(self, name: str, manifest: dict | None, samples=None, preview=True):
        run = self.root / name
        run.mkdir()
        images = run / "images"
        images.mkdir()
        if preview:
            (images / "a.png").write_bytes(_PNG)
            (images / "b.png").write_bytes(_PNG)
            (run / "stages").mkdir()
            (run / "stages" / "a.png").write_bytes(_PNG)
            (run / "stages" / "b.png").write_bytes(_PNG)
        if manifest is not None:
            (run / "stage_manifest.json").write_text(json.dumps(manifest), encoding="utf-8")
        if samples is not None:
            (run / "device_samples.json").write_text(json.dumps(samples), encoding="utf-8")
        return run

    def test_route_serves_projected_manifest(self):
        self._write_run(
            "live_run",
            {
                "run_id": "live_run",
                "pipeline": "generation",
                "stages": [
                    _aligned_stage("cached-node", "stages/a.png", cached=True, node_id="3"),
                    _aligned_stage(
                        "short-node",
                        "stages/b.png",
                        node_id="7",
                        start_ms=120,
                        end_ms=160,
                    ),
                ],
            },
            samples=[{"t_ms": 0}, {"t_ms": 100}, {"t_ms": 200}],
        )
        status, body, ctype = routes.handle(
            "GET", "/research/runs/live_run/stage-manifest", {}, None, b"", None
        )
        self.assertEqual(status, 200)
        self.assertTrue(ctype.startswith("application/json"), ctype)
        self.assertEqual(body["run_id"], "live_run")
        self.assertEqual(body["overlay_mode"], "overlay")
        self.assertEqual(body["stages"][0]["timing"]["mark"], "cached")
        self.assertEqual(body["stages"][1]["timing"]["sample_mark"], "unsampled")
        self.assertEqual(body["stages"][0]["preview"], "stages/a.png")
        self.assertEqual(get_manifest("live_run")["source"], "stage_manifest.json")

    def test_route_refuses_overlay_when_alignment_fails(self):
        self._write_run(
            "bad_align",
            {
                "run_id": "bad_align",
                "pipeline": "stitch",
                "stages": [
                    _aligned_stage("a", "stages/a.png"),
                    {
                        "stage_id": "b",
                        "preview": "stages/b.png",
                        "coords": {"width": 10, "height": 10, "has_transform": False},
                    },
                ],
            },
        )
        status, body, _ = routes.handle(
            "GET", "/research/runs/bad_align/stage-manifest", {}, None, b"", None
        )
        self.assertEqual(status, 200)
        self.assertEqual(body["overlay_mode"], "separate")
        self.assertFalse(body["stages"][1]["alignment"]["ok"])

    def test_requested_run_owns_the_manifest_and_preview(self):
        self._write_run(
            "copy",
            {"run_id": "original", "pipeline": "generation", "stages": [_aligned_stage("a", "images/a.png")]},
        )
        body = get_manifest("copy")
        self.assertEqual(body["run_id"], "copy")
        self.assertEqual(get_preview(body["run_id"], body["stages"][0]["preview"])[0], _PNG)

    def test_route_keeps_invalid_evidence_out_of_preview_and_timing(self):
        self._write_run(
            "mixed",
            {
                "pipeline": "stitch",
                "stages": [
                    _aligned_stage("a", "a.png", parent_id="first", start_ms=0, end_ms=10),
                    _aligned_stage("b", "b.png", parent_id="second", start_ms=8, end_ms=2),
                    {"coords": {"scale": float("nan")}, "start_ms": True, "end_ms": float("inf")},
                ],
            },
            samples=[{"t_ms": False}, {"t_ms": float("nan")}, "3", -1, 0, {"t_ms": 10}],
        )
        body = get_manifest("mixed")
        self.assertEqual(body["overlay_mode"], "separate")
        self.assertEqual(body["samples"], [{"t_ms": 0}, {"t_ms": 10}])
        first, second, third = body["stages"]
        self.assertEqual(first["timing"]["sample_count"], 2)
        self.assertEqual(second["timing"]["mark"], "incomplete")
        self.assertEqual(third["timing"]["mark"], "incomplete")
        self.assertIsNone(third["start_ms"])
        self.assertIsNone(third["end_ms"])
        json.dumps(body, allow_nan=False)

    def test_preview_route_returns_png_bytes(self):
        self._write_run(
            "live_run",
            {
                "run_id": "live_run",
                "pipeline": "generation",
                "stages": [_aligned_stage("a", "stages/a.png")],
            },
        )
        status, body, ctype = routes.handle(
            "GET",
            "/research/runs/live_run/stage-preview",
            {"file": ["stages/a.png"]},
            None,
            b"",
            None,
        )
        self.assertEqual(status, 200)
        self.assertEqual(ctype, "image/png")
        self.assertEqual(body, _PNG)
        data, mime = get_preview("live_run", "stages/a.png")
        self.assertEqual(mime, "image/png")
        self.assertEqual(data, _PNG)

    def test_preview_refuses_escape(self):
        self._write_run("live_run", {"run_id": "live_run", "pipeline": "generation", "stages": []})
        with self.assertRaises(JobError) as ctx:
            get_preview("live_run", "../secret.png")
        self.assertEqual(ctx.exception.status, 400)

    def test_missing_run_is_404(self):
        with self.assertRaises(JobError) as ctx:
            routes.handle("GET", "/research/runs/no_such/stage-manifest", {}, None, b"", None)
        self.assertEqual(ctx.exception.status, 404)

    def test_run_without_manifest_synthesizes_separate_views(self):
        self._write_run("plain_run", None)
        body = get_manifest("plain_run")
        self.assertEqual(body["source"], "synthesized")
        self.assertEqual(body["overlay_mode"], "separate")
        self.assertEqual(len(body["stages"]), 2)
        self.assertFalse(body["stages"][0]["alignment"]["ok"])


if __name__ == "__main__":
    unittest.main()
