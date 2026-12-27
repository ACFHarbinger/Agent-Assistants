"""Pinned ComfyUI workflow files, and where the host keeps them."""

from __future__ import annotations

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
        self.assertTrue(report["ok"], report["workflows"])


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

    def test_what_stayed_behind_is_still_read_from_the_old_parent(self) -> None:
        """Only the workflows moved: prompts are still beside the model and node locks."""
        root = self._host(_NEW)
        prompts = root / "pipeline" / "data" / "comfyui" / "prompts"
        prompts.mkdir(parents=True)
        (prompts / "kept.json").write_text('{"workflow": "in_new"}', encoding="utf-8")
        listed = catalog()["prompts"]
        self.assertEqual([item["asset_id"] for item in listed], ["kept"])
        self.assertNotIn("workflow is not a pinned workflow file", listed[0]["issues"])


if __name__ == "__main__":
    unittest.main()
