"""Read-only stitch edit history and lineage readout (#454)."""

from __future__ import annotations

import hashlib
import json
import os
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

from src.dashboard import stitch_lineage
from src.server import routes
from src.shared.errors import JobError

from rp_host import needs_host


def _write(path: Path, text: str) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text, encoding="utf-8")


@needs_host("pipeline/src/anim/edit_history.py")
class StitchLineageTests(unittest.TestCase):
    def setUp(self) -> None:
        self._tmp = tempfile.TemporaryDirectory()
        self.root = Path(self._tmp.name).resolve()
        self.data = self.root / "data"
        self.data.mkdir()
        self.env_patch = patch.dict(os.environ, {"ROGUE_PLAY_DATA": str(self.data)}, clear=False)
        self.env_patch.start()
        self.out_dir = self.data / "stitch"
        self.out_dir.mkdir()
        self.output = self.out_dir / "hist_stitch1.png"
        self.output.write_bytes(b"png-bytes")
        self.adj = self.out_dir / "hist_stitch1_adjustments.json"
        _write(self.adj, json.dumps({"frames": [{"path": "a.png"}]}) + "\n")
        self.history = self.out_dir / "hist_edit_history.jsonl"
        self.lineage = self.out_dir / "hist_stitch1_lineage.json"

    def tearDown(self) -> None:
        self.env_patch.stop()
        self._tmp.cleanup()

    def _plant(self) -> None:
        event = {
            "schema": "rp-stitch-edit@1",
            "edit_id": "edit-1",
            "seq": 1,
            "kind": "disable_edge",
            "time": "2026-12-30T00:00:00+00:00",
            "reviewer": "reviewer-a",
            "reason": "skip edge pulls the pan off the ink line",
            "status": "committed",
            "parent_snapshot_id": "snap-0",
            "resulting_snapshot_id": "snap-1",
            "resulting_digest": "abc",
            "result_output_path": str(self.output),
            "previous": {"disabled": False, "edge": [0, 2]},
            "new": {"disabled": True, "edge": [0, 2]},
            "affected": {"edge": [0, 2], "frames": [0, 2]},
        }
        _write(self.history, json.dumps(event, sort_keys=True) + "\n")
        lineage = {
            "schema": "rp-stitch-lineage@1",
            "output_path": str(self.output),
            "output_digest": "out-digest",
            "source_digest": "src-digest",
            "time_range": {"start_ms": 1000, "end_ms": 1120, "start_index": 0, "end_index": 3},
            "frames": [
                {"index": 0, "path": str(self.out_dir / "frame_00.png"), "sha256": "f0", "t_ms": 1000},
                {"index": 1, "path": str(self.out_dir / "frame_01.png"), "sha256": "f1", "t_ms": 1040},
            ],
            "settings": {"engine": "asp", "pan_mode": "skip"},
            "review_state": "edited",
            "sidecar_digests": {},
            "sidecar_paths": {},
            "edit_ids": ["edit-1"],
            "snapshot_id": "snap-1",
        }
        _write(self.lineage, json.dumps(lineage, indent=2, sort_keys=True) + "\n")

    def test_lists_history_and_lineage_for_a_chosen_output(self) -> None:
        self._plant()
        before_history = self.history.read_bytes()
        before_lineage = self.lineage.read_bytes()
        snap = stitch_lineage.readout(self.output)
        self.assertFalse(snap["wrote"])
        self.assertEqual(snap["history"][0]["kind"], "disable_edge")
        self.assertEqual(snap["history"][0]["reviewer"], "reviewer-a")
        self.assertEqual(snap["lineage"]["schema"], "rp-stitch-lineage@1")
        self.assertEqual(snap["lineage"]["review_state"], "edited")
        self.assertEqual(snap["lineage"]["source_digest"], "src-digest")
        self.assertEqual(len(snap["lineage"]["frames"]), 2)
        self.assertFalse(snap["missing"]["history"])
        self.assertFalse(snap["missing"]["lineage"])
        self.assertEqual(self.history.read_bytes(), before_history)
        self.assertEqual(self.lineage.read_bytes(), before_lineage)

    def test_host_verifies_the_same_output_and_detects_changed_frame_bytes(self) -> None:
        self._plant()
        doc = json.loads(self.lineage.read_text())
        doc["output_digest"] = hashlib.sha256(self.output.read_bytes()).hexdigest()
        hashes = []
        for row in doc["frames"]:
            frame = Path(row["path"])
            frame.write_bytes(frame.name.encode())
            row["sha256"] = hashlib.sha256(frame.read_bytes()).hexdigest()
            hashes.append(row["sha256"])
        doc["source_digest"] = hashlib.sha256(json.dumps(hashes, separators=(",", ":")).encode()).hexdigest()
        self.lineage.write_text(json.dumps(doc))
        snap = stitch_lineage.readout(self.output)
        self.assertTrue(snap["lineage_verified"], snap["lineage_verify_error"])
        Path(doc["frames"][0]["path"]).write_bytes(b"edited")
        self.assertFalse(stitch_lineage.readout(self.output)["lineage_verified"])
        doc["output_path"] = str(self.out_dir / "different.png")
        self.lineage.write_text(json.dumps(doc))
        self.assertIn("another output", stitch_lineage.readout(self.output)["lineage_verify_error"])

    def test_missing_history_and_lineage_are_reported(self) -> None:
        snap = stitch_lineage.readout(self.output)
        self.assertTrue(snap["missing"]["history"])
        self.assertTrue(snap["missing"]["lineage"])
        self.assertEqual(snap["history"], [])
        self.assertIsNone(snap["lineage"])
        self.assertFalse(snap["wrote"])

    def test_missing_output_with_lineage_is_still_readable(self) -> None:
        self._plant()
        self.output.unlink()
        snap = stitch_lineage.readout(self.output)
        self.assertTrue(snap["missing"]["output"])
        self.assertEqual(snap["lineage"]["output_digest"], "out-digest")

    def test_absent_output_history_and_lineage_is_404(self) -> None:
        missing = self.out_dir / "gone_stitch1.png"
        with self.assertRaises(JobError) as raised:
            stitch_lineage.readout(missing)
        self.assertEqual(raised.exception.status, 404)

    def test_path_outside_data_root_is_refused(self) -> None:
        with tempfile.TemporaryDirectory() as other:
            stray = Path(other).resolve() / "x_stitch1.png"
            stray.write_bytes(b"png")
            with self.assertRaises(JobError) as raised:
                stitch_lineage.readout(stray)
            self.assertEqual(raised.exception.status, 403)

    def test_truncated_history_is_reported_without_rewriting(self) -> None:
        self._plant()
        truncated = self.history.read_bytes() + b'{"schema":"rp-stitch-edit@1"'
        self.history.write_bytes(truncated)
        snap = stitch_lineage.readout(self.output)
        self.assertTrue(snap["history_truncated"])
        self.assertEqual(len(snap["history"]), 1)
        self.assertEqual(self.history.read_bytes(), truncated)

    def test_list_outputs_finds_lineage_joins(self) -> None:
        self._plant()
        listed = stitch_lineage.list_outputs()
        names = {row["name"] for row in listed["outputs"]}
        self.assertIn("hist_stitch1.png", names)
        self.assertFalse(listed["wrote"])

    def test_empty_path_lists_outputs(self) -> None:
        self._plant()

        class _Req:
            def q(self, key, default=""):
                return default

        listed = stitch_lineage.get_lineage(_Req())
        self.assertTrue(listed["outputs"])

    def test_routes_are_claimed(self) -> None:
        self.assertTrue(routes.claims("GET", "/stitch-lineage"))
        self.assertTrue(routes.claims("GET", "/stitch-lineage/outputs"))
        self.assertFalse(routes.claims("POST", "/stitch-lineage"))


if __name__ == "__main__":
    unittest.main()
