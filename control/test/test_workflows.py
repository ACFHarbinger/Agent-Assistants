"""Pinned ComfyUI workflow files, and where the host keeps them."""

from __future__ import annotations

import json
import os
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

from src.artlab.jobs import workflow_names
from src.dashboard.review.catalog import catalog
from src.shared.paths import workflows_dir
from src.workflows.check import check_workflows

from rp_host import needs_host

_NEW = "generation/output/workflows"
_OLD = "pipeline/data/comfyui/workflows"


class WorkflowCheckTests(unittest.TestCase):
    @needs_host(_NEW)
    def test_repo_workflows(self) -> None:
        report = check_workflows()
        names = [item["name"] for item in report["workflows"]]
        self.assertIn("card_art", names)
        card = next(item for item in report["workflows"] if item["name"] == "card_art")
        self.assertEqual(card["format"], "rp-comfy-segments@1")
        self.assertFalse(card["issues"], card)
        nested = [item["name"] for item in report["workflows"] if "/" in item["name"]]
        self.assertTrue(nested, "nested workflow graphs under api/ or experiments/ are checked")


class WorkflowFolderTests(unittest.TestCase):
    """A made-up host per case, so neither place is taken from the checkout the tests run in."""

    def _host(self, *folders: str) -> Path:
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        root = Path(tmp.name).resolve()
        for folder in folders:
            (root / folder).mkdir(parents=True)
            name = "in_new" if folder == _NEW else "in_old"
            (root / folder / f"{name}.json").write_text("{}", encoding="utf-8")
        env = patch.dict(os.environ, {"ROGUE_PLAY_HOST_ROOT": str(root)})
        env.start()
        self.addCleanup(env.stop)
        return root

    def _listed_everywhere(self, names: list[str]) -> None:
        self.assertEqual(workflow_names(), names, "the Job Queue's list")
        self.assertEqual(
            [item["name"] for item in check_workflows()["workflows"]], names, "the check"
        )
        self.assertEqual([item["name"] for item in catalog()["workflows"]], names, "the catalog")

    def test_the_new_folder_is_read(self) -> None:
        root = self._host(_NEW)
        self.assertEqual(workflows_dir(), root / _NEW)
        self._listed_everywhere(["in_new"])

    def test_a_host_that_still_has_the_old_folder_is_read_from_there(self) -> None:
        root = self._host(_OLD)
        self.assertEqual(workflows_dir(), root / _OLD)
        self._listed_everywhere(["in_old"])

    def test_the_new_folder_wins_over_one_left_behind(self) -> None:
        root = self._host(_OLD, _NEW)
        self.assertEqual(workflows_dir(), root / _NEW)
        self._listed_everywhere(["in_new"])

    def test_a_host_with_neither_lists_nothing_and_names_the_new_place(self) -> None:
        root = self._host()
        self.assertEqual(workflows_dir(), root / _NEW)
        self.assertFalse(workflows_dir().exists(), "asking where the folder is never creates it")
        self._listed_everywhere([])
        report = check_workflows()
        self.assertFalse(report["ok"])
        self.assertIn("workflows directory is missing", report["issues"])

    def test_what_stayed_behind_is_still_read_from_the_old_parent(self) -> None:
        """Only the workflows moved: prompts are still beside the model and node locks."""
        root = self._host(_NEW)
        prompts = root / "pipeline" / "data" / "comfyui" / "prompts"
        prompts.mkdir(parents=True)
        (prompts / "kept.json").write_text('{"workflow": "in_new"}', encoding="utf-8")
        listed = catalog()["prompts"]
        self.assertEqual([item["asset_id"] for item in listed], ["kept"])
        self.assertNotIn("workflow is not a pinned workflow file", listed[0]["issues"])


class WorkflowModelReferenceTests(unittest.TestCase):
    """Bare checkpoint filenames and nested graphs, against a temp workflows folder."""

    def setUp(self) -> None:
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name).resolve()
        self.workflows = self.root / _NEW
        self.workflows.mkdir(parents=True)
        env = patch.dict(os.environ, {"ROGUE_PLAY_HOST_ROOT": str(self.root)})
        env.start()
        self.addCleanup(env.stop)
        keys = patch("src.workflows.check._model_keys",
                     return_value={"checkpoints/Illustrious-XL-v2.0.safetensors"})
        keys.start()
        self.addCleanup(keys.stop)

    def _write(self, relative: str, payload: dict) -> None:
        path = self.workflows / relative
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(json.dumps(payload), encoding="utf-8")

    def _graph(self, ckpt: str) -> dict:
        return {
            "format": "rp-comfy-segments@1",
            "pipeline": ["sample"],
            "ckpt_name": ckpt,
        }

    def test_a_known_bare_filename_is_accepted(self) -> None:
        self._write("card_art.json", self._graph("Illustrious-XL-v2.0.safetensors"))
        report = check_workflows()
        self.assertEqual(report["workflows"][0]["issues"], [])
        self.assertTrue(report["ok"])

    def test_a_missing_basename_is_an_issue(self) -> None:
        self._write("card_art.json", self._graph("not-in-the-ledger.safetensors"))
        report = check_workflows()
        self.assertIn("unknown model reference: not-in-the-ledger.safetensors",
                      report["workflows"][0]["issues"])
        self.assertFalse(report["ok"])

    def test_a_nested_graph_is_checked(self) -> None:
        self._write("card_art.json", self._graph("Illustrious-XL-v2.0.safetensors"))
        self._write("experiments/nested.json", self._graph("missing-nested.safetensors"))
        report = check_workflows()
        names = [item["name"] for item in report["workflows"]]
        self.assertIn("card_art", names)
        self.assertIn("experiments/nested", names)
        nested = next(item for item in report["workflows"] if item["name"] == "experiments/nested")
        self.assertIn("unknown model reference: missing-nested.safetensors", nested["issues"])
        self.assertFalse(report["ok"])

    def test_folder_file_and_lock_key_match_the_ledger(self) -> None:
        self._write("folder.json", self._graph("checkpoints/Illustrious-XL-v2.0.safetensors"))
        report = check_workflows()
        self.assertEqual(report["workflows"][0]["issues"], [])


class WorkflowLedgerFailClosedTests(unittest.TestCase):
    """A missing or unreadable ledger must fail the check even when graphs look fine."""

    def setUp(self) -> None:
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name).resolve()
        self.workflows = self.root / _NEW
        self.workflows.mkdir(parents=True)
        env = patch.dict(os.environ, {"ROGUE_PLAY_HOST_ROOT": str(self.root)})
        env.start()
        self.addCleanup(env.stop)
        (self.workflows / "card_art.json").write_text(
            json.dumps({
                "format": "rp-comfy-segments@1",
                "pipeline": ["sample"],
                "ckpt_name": "Illustrious-XL-v2.0.safetensors",
            }),
            encoding="utf-8",
        )

    def test_a_missing_ledger_is_not_ok(self) -> None:
        with patch("src.workflows.check.load_lock", side_effect=FileNotFoundError("ledger")):
            report = check_workflows()
        self.assertFalse(report["ok"])
        self.assertIn("model ledger is missing or unreadable", report["issues"])

    def test_an_unreadable_ledger_is_not_ok(self) -> None:
        with patch("src.workflows.check.load_lock", side_effect=PermissionError("ledger")):
            report = check_workflows()
        self.assertFalse(report["ok"])
        self.assertIn("model ledger is missing or unreadable", report["issues"])

    def test_a_ledger_without_models_is_not_ok(self) -> None:
        with patch("src.workflows.check.load_lock", return_value={}):
            report = check_workflows()
        self.assertFalse(report["ok"])
        self.assertIn("model ledger is missing or unreadable", report["issues"])

    def test_a_readable_ledger_and_known_model_stay_ok(self) -> None:
        lock = {"models": {"checkpoints/Illustrious-XL-v2.0.safetensors": {}}}
        with patch("src.workflows.check.load_lock", return_value=lock):
            report = check_workflows()
        self.assertEqual(report["issues"], [])
        self.assertEqual(report["workflows"][0]["issues"], [])
        self.assertTrue(report["ok"])


if __name__ == "__main__":
    unittest.main()
