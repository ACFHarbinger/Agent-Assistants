"""Obsidian vault adopt: index in place and leave every file byte unchanged."""

from __future__ import annotations

import shutil
from pathlib import Path

from src.agents import knowledge
from src.agents.vault import get_node, list_nodes
from src.agents.vault.errors import VaultError
from src.agents.vault.obsidian import adopt

from support import TempHome

FIXTURE = Path(__file__).resolve().parent / "fixtures" / "second_mind" / "obsidian"


class ObsidianAdoptTest(TempHome):
    def setUp(self) -> None:
        super().setUp()
        knowledge.reset()
        self.vault = self.home / "obsidian"
        shutil.copytree(FIXTURE, self.vault)
        self.before = {
            path.relative_to(self.vault).as_posix(): path.read_bytes()
            for path in self.vault.rglob("*.md")
        }

    def test_adopt_indexes_without_rewriting(self) -> None:
        report = adopt(self.vault)
        self.assertEqual(report.indexed, 2)
        after = {
            path.relative_to(self.vault).as_posix(): path.read_bytes()
            for path in self.vault.rglob("*.md")
        }
        self.assertEqual(after, self.before)
        listed = {row["path"]: row for row in list_nodes()}
        self.assertIn("Daily.md", listed)
        self.assertIn("Lemma.md", listed)
        daily = get_node(listed["Daily.md"]["id"])
        self.assertIn("Morning notes", daily.body)
        constructs = {(row.path, row.construct) for row in report.unresolved}
        self.assertIn(("Daily.md", "embed"), constructs)
        self.assertIn(("Daily.md", "callout"), constructs)
        self.assertTrue(
            any(
                row.path == "Daily.md" and row.construct == "frontmatter"
                for row in report.unresolved
            )
        )

    def test_missing_folder_is_refused(self) -> None:
        with self.assertRaises(VaultError):
            adopt(self.home / "missing")

    def test_adopt_drops_the_previous_vault_index(self) -> None:
        from src.agents.vault import create_node, list_nodes, set_vault_root

        previous = self.home / "old-vault"
        previous.mkdir()
        set_vault_root(previous)
        create_node("Old", "from the previous vault")
        self.assertEqual(len(list_nodes()), 1)
        adopt(self.vault)
        paths = {row["path"] for row in list_nodes()}
        self.assertNotIn("Old.md", paths)
        self.assertEqual(paths, {"Daily.md", "Lemma.md"})
