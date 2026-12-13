"""data-viz plugin: CSV/JSON charts without a DOM. Port of the JS plugin tests."""

from __future__ import annotations

from src.agents.plugins import grants as grant_store
from src.agents.plugins.knowledge import FileVault
from src.agents.plugins.loader import invoke_plugin

from support import TempHome

CSV = "step,loss,<b>acc</b>\n1,0.9,0.1\n2,0.5,0.4\n3,0.3,0.7\n"
JSON_COLUMNS = '{"epoch": [1, 2, 3], "reward": [3, 5, 4]}'


class DataVizTest(TempHome):
    def setUp(self) -> None:
        super().setUp()
        grant_store.set_grants(
            "data-viz",
            ["read_nodes", "read_data_files", "ui_slot:experiment-panel:data-viz"],
        )
        self.store = FileVault(self.home / "vault")
        self.note = self.store._write_note({
            "id": "e1",
            "title": "Run 1",
            "path": "Run 1.md",
            "body": "",
            "supertags": ["Experiment"],
            "related": [],
            "might_unblock": [],
            "data_files": [],
        })
        self.store.attach_data_file("e1", "loss.csv", CSV, "csv")
        self.store.attach_data_file("e1", "reward.json", JSON_COLUMNS, "json")

    def test_charts_attached_experiment_files(self) -> None:
        out = invoke_plugin(
            "data-viz", "render", {"id": "e1"}, store=self.store,
        )
        html = out["html"]
        self.assertIn("<svg", html)
        self.assertIn("loss.csv", html)
        self.assertIn("reward.json", html)
        self.assertIn("<polyline", html)
        self.assertIn("<table", html)

    def test_clears_the_slot_for_a_non_experiment(self) -> None:
        other = self.store._write_note({
            "id": "p1", "title": "A paper", "path": "paper.md", "body": "",
            "supertags": ["Paper"], "related": [], "might_unblock": [], "data_files": [],
        })
        out = invoke_plugin(
            "data-viz", "onNodeOpen", {"node": other}, store=self.store,
        )
        self.assertEqual(out["html"], "")

    def test_example_plugin_is_a_placeholder(self) -> None:
        grant_store.set_grants(
            "example-data-viz",
            ["read_nodes", "ui_slot:experiment-panel:data-viz"],
        )
        out = invoke_plugin(
            "example-data-viz", "onNodeOpen",
            {"node": {"id": "e1", "supertags": ["Experiment"]}},
            store=self.store,
        )
        self.assertIn("placeholder", out["html"].lower())
