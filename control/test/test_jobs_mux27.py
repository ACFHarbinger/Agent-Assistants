"""Tests for M-UX-27 (#557): unified 4-source job list, waiting_for_history, and pre-GPU estimate.

Uses isolated temp directories for ROGUE_PLAY_DATA and ROGUE_PLAY_HOT; never
touches live user data or GPUs.
"""

from __future__ import annotations

import os
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

from src.dashboard.bridge import jobs as wb
from src.server import routes


class UnifiedJobsMux27Tests(unittest.TestCase):
    def setUp(self) -> None:
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.tmp = Path(tmp.name)
        env = patch.dict(
            os.environ,
            {
                "ROGUE_PLAY_DATA": str(self.tmp / "data"),
                "ROGUE_PLAY_HOT": str(self.tmp / "hot"),
            },
        )
        env.start()
        self.addCleanup(env.stop)

    def test_joins_four_sources_on_provider_and_native_id_without_duplicates(self) -> None:
        shared_hex = "a" * 32
        payload = wb.aggregate_jobs(
            artlab_jobs=[
                {
                    "id": shared_hex,
                    "workflow": "portrait.v1",
                    "asset_id": "char.aria",
                    "status": "pending",
                    "created": "2026-12-30T10:00:00Z",
                },
                {
                    "id": shared_hex,
                    "workflow": "portrait.v1",
                    "asset_id": "char.aria",
                    "status": "kept",
                    "created": "2026-12-30T10:00:00Z",
                    "decision_at": "2026-12-30T10:05:00Z",
                },
            ],
            pipeline_jobs=[
                {
                    "id": shared_hex,
                    "kind": "extract",
                    "state": "running",
                    "created": "2026-12-30T10:01:00Z",
                    "gpu_request": {"count": 1, "vram_gb": 8},
                    "progress": 0.4,
                    "status_text": "frame 4/10",
                }
            ],
            workbench_jobs=[
                {
                    "id": "0123456789abcdef",
                    "kind": "train",
                    "name": "lora_v1",
                    "status": "failed",
                    "gpu": True,
                    "gpu_slot": 0,
                    "created_at": "2026-12-30T10:02:00Z",
                },
                {
                    "id": "0123456789abcdef",
                    "kind": "train",
                    "name": "lora_v1",
                    "status": "failed",
                    "gpu": True,
                    "gpu_slot": 0,
                    "created_at": "2026-12-30T10:02:00Z",
                },
            ],
            research_jobs=[
                {
                    "id": "b" * 32,
                    "status": "waiting_gpu",
                    "name": "style_exp_1",
                    "request": {"kind": "style_lab", "run": "style_exp_1", "shots": "t1"},
                    "created": "2026-12-30T10:03:00Z",
                }
            ],
        )
        jobs = payload["jobs"]
        # 4 distinct (provider, native_id) pairs even though artlab and pipeline share shared_hex
        # and artlab/workbench each had duplicate entries.
        self.assertEqual(len(jobs), 4)
        by_key = {(j["provider"], j["native_id"]): j for j in jobs}
        self.assertEqual(len(by_key), 4)

        art = by_key[("artlab", shared_hex)]
        self.assertEqual(art["native_status"], "kept")
        self.assertEqual(art["state"], "done")
        self.assertFalse(art["can_cancel"])
        self.assertFalse(art["can_retry"])
        self.assertIsNone(art["cancel_endpoint"])

        pipe = by_key[("pipeline", shared_hex)]
        self.assertEqual(pipe["native_status"], "running")
        self.assertEqual(pipe["state"], "running")
        self.assertTrue(pipe["can_cancel"])
        self.assertFalse(pipe["can_retry"])
        self.assertEqual(pipe["cancel_endpoint"], f"/jobs/pipeline/{shared_hex}/cancel")

        wb_row = by_key[("workbench", "0123456789abcdef")]
        self.assertEqual(wb_row["native_status"], "failed")
        self.assertTrue(wb_row["can_retry"])
        self.assertFalse(wb_row["can_cancel"])
        self.assertEqual(wb_row["retry_endpoint"], "/workbench/runs")

        res = by_key[("research", "b" * 32)]
        self.assertEqual(res["native_status"], "waiting_gpu")
        self.assertTrue(res["can_cancel"])
        self.assertFalse(res["can_retry"])
        self.assertEqual(res["cancel_endpoint"], f"/research/runs/jobs/{'b' * 32}/cancel")

    def test_waiting_for_history_reconciles_late_success_without_duplicate_submission(self) -> None:
        native_id = "fedcba9876543210"
        # Poll 1: active comfyui workbench generation running on GPU.
        poll1 = wb.aggregate_jobs(
            workbench_jobs=[
                {
                    "id": native_id,
                    "kind": "comfyui",
                    "name": "hero_pass_1",
                    "status": "running",
                    "gpu": True,
                    "gpu_slot": 0,
                    "created_at": "2026-12-30T11:00:00Z",
                }
            ]
        )
        self.assertEqual(poll1["jobs"][0]["state"], "running")

        # Poll 2: interrupted / temporarily missing before history arrives -> waiting_for_history.
        poll2 = wb.aggregate_jobs(
            workbench_jobs=[],
            prior_jobs=poll1["jobs"],
            offline_providers=["workbench"],
            max_wait_polls=3,
        )
        self.assertEqual(len(poll2["jobs"]), 1)
        held = poll2["jobs"][0]
        self.assertEqual((held["provider"], held["native_id"]), ("workbench", native_id))
        self.assertEqual(held["state"], "waiting_for_history")
        self.assertFalse(held["can_cancel"])
        self.assertFalse(held["can_retry"])  # prevents duplicate submission while waiting!
        self.assertEqual(held["history_polls_waited"], 1)

        # Poll 3: late success arrives via history -> replaces waiting_for_history in-place.
        poll3 = wb.aggregate_jobs(
            workbench_jobs=[],
            prior_jobs=poll2["jobs"],
            history_records={("workbench", native_id): {"status": "done"}},
            max_wait_polls=3,
        )
        self.assertEqual(len(poll3["jobs"]), 1)
        resolved = poll3["jobs"][0]
        self.assertEqual((resolved["provider"], resolved["native_id"]), ("workbench", native_id))
        self.assertEqual(resolved["state"], "done")
        self.assertTrue(resolved["reconciled_from_history"])
        self.assertFalse(resolved["can_retry"])

    def test_waiting_for_history_expires_to_lost_after_grace_window(self) -> None:
        native_id = "1122334455667788"
        prior = wb.aggregate_jobs(
            workbench_jobs=[
                {
                    "id": native_id,
                    "kind": "comfyui",
                    "name": "drop_1",
                    "status": "interrupted",
                    "gpu": True,
                    "created_at": "2026-12-30T11:00:00Z",
                }
            ],
            max_wait_polls=2,
        )
        self.assertEqual(prior["jobs"][0]["state"], "waiting_for_history")
        self.assertFalse(prior["jobs"][0]["can_retry"])

        after = wb.aggregate_jobs(
            workbench_jobs=[],
            prior_jobs=prior["jobs"],
            max_wait_polls=2,
        )
        self.assertEqual(after["jobs"][0]["state"], "lost")
        self.assertTrue(after["jobs"][0]["can_retry"])

    def test_advisory_pre_gpu_estimate_requires_5_runs_and_hides_outside_2x(self) -> None:
        queued_train = {
            "id": "0011223344556677",
            "kind": "train",
            "name": "lora_next",
            "status": "waiting_gpu",
            "gpu": True,
            "gpu_slot": 0,
            "created_at": "2026-12-30T12:00:00Z",
        }
        running_train = {
            "id": "8899aabbccddeeff",
            "kind": "train",
            "name": "lora_active",
            "status": "running",
            "gpu": True,
            "gpu_slot": 0,
            "created_at": "2026-12-30T11:59:00Z",
        }

        # 4 runs (<5) -> estimate is not calibrated / hidden.
        four_peaks = [{"kind": "train", "peak_vram_mib": 9000 + i * 200, "duration_s": 30.0} for i in range(4)]
        under = wb.aggregate_jobs(workbench_jobs=[queued_train], peak_runs=four_peaks)
        self.assertIsNone(under["jobs"][0]["resource_estimate"])
        self.assertFalse(under["estimates"]["train"]["visible"])

        # 5 runs all within 2x of median -> pre-GPU job gets advisory estimate, running job does not.
        five_good = [
            {"kind": "train", "peak_vram_mib": p, "duration_s": 42.0}
            for p in (8200, 8800, 9000, 9400, 10200)
        ]
        good = wb.aggregate_jobs(workbench_jobs=[queued_train, running_train], peak_runs=five_good)
        by_id = {j["native_id"]: j for j in good["jobs"]}
        est = by_id["0011223344556677"]["resource_estimate"]
        self.assertIsNotNone(est)
        self.assertTrue(est["visible"])
        self.assertTrue(est["advisory"])
        self.assertTrue(est["within_2x"])
        self.assertEqual(est["sample_count"], 5)
        self.assertAlmostEqual(est["estimated_vram_mib"], 9000.0)
        self.assertIsNone(by_id["8899aabbccddeeff"]["resource_estimate"])

        # 5 runs where one peak or prior estimate is outside 2x -> automatically removed/hidden!
        five_bad = [
            {"kind": "train", "peak_vram_mib": 9000, "estimated_vram_mib": 9000},
            {"kind": "train", "peak_vram_mib": 9200, "estimated_vram_mib": 9000},
            {"kind": "train", "peak_vram_mib": 9400, "estimated_vram_mib": 9000},
            {"kind": "train", "peak_vram_mib": 9100, "estimated_vram_mib": 9000},
            {"kind": "train", "peak_vram_mib": 21000, "estimated_vram_mib": 9000},  # 2.33x > 2.0x
        ]
        bad = wb.aggregate_jobs(workbench_jobs=[queued_train], peak_runs=five_bad)
        self.assertIsNone(bad["jobs"][0]["resource_estimate"])
        self.assertFalse(bad["estimates"]["train"]["visible"])
        self.assertFalse(bad["estimates"]["train"]["within_2x"])
        self.assertIn("2x", bad["estimates"]["train"]["removed_reason"])

    def test_workbench_runs_route_supports_unified_query_and_preserves_legacy(self) -> None:
        mgr = wb.WorkbenchRunManager(root=self.tmp / "data" / "workbench")
        with patch.object(wb, "_DEFAULT_MANAGER", mgr), patch("src.dashboard.bridge.jobs.manager._DEFAULT_MANAGER", mgr):
            code, legacy, _ = routes.handle("GET", "/workbench/runs", {}, None, b"", None)
            self.assertEqual(code, 200)
            self.assertIn("runs", legacy)
            self.assertNotIn("providers", legacy)

            code, unified, _ = routes.handle("GET", "/workbench/runs", {"unified": ["1"]}, None, b"", None)
            self.assertEqual(code, 200)
            self.assertIn("jobs", unified)
            self.assertEqual(set(unified["providers"].keys()), set(wb.PROVIDERS))


if __name__ == "__main__":
    unittest.main()
