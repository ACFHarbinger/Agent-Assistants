"""Tests for WSmart-Route run-bundle import, manifest readers, and LAB1 parser."""

from __future__ import annotations

import gzip
import hashlib
import json
import unittest
from pathlib import Path

from src.agents.lab.wsmart_import import (
    compute_metrics_sha256,
    get_run,
    import_run,
    list_runs,
    parse_lab1_lines,
    read_file_manifest_csv_gz,
)

from support import TempHome

FIXTURES = Path(__file__).resolve().parents[1] / "src" / "agents" / "lab" / "fixtures" / "claims"


def _sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def _make_bundle(root: Path, run_id: str = "cvrp-seed-1", **overrides) -> tuple[Path, str]:
    bundle = root / run_id
    bundle.mkdir(parents=True, exist_ok=True)
    log_bytes = b'{"day":1,"cost":12.5}\n'
    (bundle / "day.jsonl").write_bytes(log_bytes)
    metrics = {"cost": 12.5}
    objective = {"values": [12.5], "sense": ["min"]}
    metrics_sha = compute_metrics_sha256(metrics, objective, True)
    manifest = {
        "schema_version": 1,
        "run_id": run_id,
        "problem": "cvrp",
        "instance_sha256": _sha256(b"instance"),
        "graph_id": "presets/classic_chain",
        "graph_sha256": _sha256(b"graph"),
        "seed": 1,
        "feasible": True,
        "objective": objective,
        "metrics": metrics,
        "metrics_sha256": metrics_sha,
        "artifacts": [
            {"role": "log", "path": "day.jsonl", "sha256": _sha256(log_bytes), "media_type": "application/x-ndjson"}
        ],
        "streams": {"route.slots.acceptance": 101},
    }
    manifest.update(overrides)
    (bundle / "run_manifest.json").write_text(json.dumps(manifest), encoding="utf-8")
    return bundle, metrics_sha


class WSmartImportTest(TempHome):
    def test_import_valid_bundle_and_verify_metric_hash(self) -> None:
        bundle, expected_sha = _make_bundle(self.home / "archives")
        imported = import_run(bundle, expected_metrics_sha256=expected_sha)
        self.assertEqual(imported.run_id, "cvrp-seed-1")
        self.assertEqual(imported.metrics_sha256, expected_sha)
        self.assertTrue(imported.golden_eligible)
        self.assertFalse(imported.exploration_mode)
        self.assertEqual(imported.streams, {"route.slots.acceptance": 101})
        self.assertTrue(imported.artifacts[0].verified)
        self.assertEqual(get_run("cvrp-seed-1").metrics_sha256, expected_sha)
        self.assertEqual([r.run_id for r in list_runs()], ["cvrp-seed-1"])

    def test_exploration_and_wall_clock_runs_are_non_golden(self) -> None:
        bundle, _ = _make_bundle(
            self.home / "archives",
            run_id="explore-1",
            exploration_mode=True,
            budget="wall_clock",
        )
        imported = import_run(bundle)
        self.assertTrue(imported.exploration_mode)
        self.assertFalse(imported.golden_eligible)
        self.assertEqual(imported.tier, "exploration")

    def test_artifact_hash_mismatch_and_traversal_rejected(self) -> None:
        bundle, _ = _make_bundle(self.home / "archives", run_id="tampered")
        (bundle / "day.jsonl").write_bytes(b"corrupted")
        with self.assertRaisesRegex(ValueError, "artifact hash mismatch"):
            import_run(bundle)

        bad_bundle, _ = _make_bundle(
            self.home / "archives",
            run_id="escape",
            artifacts=[{"role": "log", "path": "../secret.txt", "sha256": _sha256(b"x")}],
        )
        with self.assertRaisesRegex(ValueError, "escapes"):
            import_run(bad_bundle)

    def test_metrics_hash_mismatch_rejected(self) -> None:
        bundle, _ = _make_bundle(self.home / "archives", run_id="bad-hash")
        with self.assertRaisesRegex(ValueError, "metrics hash mismatch"):
            import_run(bundle, expected_metrics_sha256="0" * 64)

    def test_import_links_experiment_note_and_empirical_claim_only(self) -> None:
        vault = self.home / "lab" / "vault" / "claims"
        vault.mkdir(parents=True)
        claim = vault / "Formalized.md"
        claim.write_text((FIXTURES / "formalized-reviewed.md").read_text(encoding="utf-8"), encoding="utf-8")
        bundle, _ = _make_bundle(self.home / "archives", run_id="exp-run-1")
        imported = import_run(
            bundle,
            create_experiment_note=True,
            claim_evidence={"path": "claims/Formalized.md", "kind": "SUPPORTS"},
        )
        self.assertEqual(imported.experiment_note, "experiments/exp-run-1.md")
        exp_note = self.home / "lab" / "vault" / "experiments" / "exp-run-1.md"
        self.assertTrue(exp_note.is_file())
        self.assertIn("exp-run-1", exp_note.read_text(encoding="utf-8"))
        updated_claim = claim.read_text(encoding="utf-8")
        self.assertIn("empirical: supported", updated_claim)
        self.assertIn("formal: formalized", updated_claim)
        self.assertIn("faithfulness: reviewed-statement", updated_claim)

    def test_import_reproduction_manifest_and_provenance(self) -> None:
        repro = self.home / "reproduction_manifest.json"
        repro.write_text(
            json.dumps(
                {
                    "extraction_revision": "abcdef1",
                    "extraction_dirty": False,
                    "code_commit": "1234567",
                    "code_dirty": False,
                    "runs": [{"id": "r1", "producing_revision": "1234567"}],
                    "dependency_lock_sha256": _sha256(b"lock"),
                    "python": "3.12.0",
                    "solvers": {"numpy": "2.0.0"},
                    "networks": {"berlin": {}},
                }
            ),
            encoding="utf-8",
        )
        imported = import_run(repro)
        self.assertEqual(imported.kind, "reproduction_manifest")
        self.assertEqual(imported.producing_revision, "1234567")
        self.assertTrue(imported.golden_eligible)

        prov_dir = self.home / "rerun_1"
        prov_dir.mkdir()
        (prov_dir / "PROVENANCE.txt").write_text(
            "main 9876543\npaper 1122334\nlaunched 2026-12-01T10:00:00Z\n",
            encoding="utf-8",
        )
        prov = import_run(prov_dir)
        self.assertEqual(prov.kind, "launch_record")
        self.assertEqual(prov.producing_revision, "9876543")
        self.assertEqual(prov.extra["paper_revision"], "1122334")

    def test_parse_lab1_lines_ignores_policy_viz_and_noise(self) -> None:
        lines = [
            "POLICY_VIZ_START:{\"foo\":1}\n",
            "ordinary stdout line\n",
            'LAB1 {"event":"progress","run_id":"r1","step":1}\n',
            'LAB1 {"event":"metric","run_id":"r1","name":"cost","value":12.5}\n',
            'LAB1 {"event":"done","run_id":"r1"}\n',
        ]
        parsed = parse_lab1_lines(lines)
        self.assertEqual([e["event"] for e in parsed], ["progress", "metric", "done"])
        with self.assertRaisesRegex(ValueError, "unknown LAB1 event"):
            parse_lab1_lines(['LAB1 {"event":"bogus"}\n'])

    def test_read_file_manifest_csv_gz(self) -> None:
        gz = self.home / "raw_log_manifest.csv.gz"
        with gzip.open(gz, "wt", encoding="utf-8", newline="") as fh:
            fh.write("path,bytes,sha256,mtime_utc\n")
            fh.write(f"outputs/r1/log.jsonl,42,{_sha256(b'x')},2026-12-01T00:00:00Z\n")
        rows = read_file_manifest_csv_gz(gz)
        self.assertEqual(len(rows), 1)
        self.assertEqual(rows[0]["bytes"], 42)


if __name__ == "__main__":
    unittest.main()
