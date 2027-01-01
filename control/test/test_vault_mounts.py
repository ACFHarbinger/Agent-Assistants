"""Read-only vault mounts: index another folder, refuse writes, keep missing rows."""

from __future__ import annotations

import shutil
import tempfile
from pathlib import Path

from src.agents import knowledge
from src.agents.vault import create_node, get_node, list_nodes, set_vault_root, update_node
from src.agents.vault.errors import VaultError
from src.agents.vault.mounts import add_mount, list_mounts, refresh_mounts, remove_mount
from src.agents.vault.notes import NodeUpdate

from support import TempHome

FIXTURE = Path(__file__).resolve().parent / "fixtures" / "second_mind" / "wiki"


class MountTest(TempHome):
    def setUp(self) -> None:
        super().setUp()
        knowledge.reset()
        self.vault = Path(tempfile.mkdtemp(prefix="ca-vault-", dir=self.home))
        set_vault_root(self.vault)
        self.mount = self.home / "wiki"
        shutil.copytree(FIXTURE, self.mount)

    def test_mount_is_listed_and_read_only(self) -> None:
        status = add_mount("wiki", self.mount)
        self.assertTrue(status.available)
        self.assertEqual(status.notes, 1)
        listed = list_nodes()
        mounted = [row for row in listed if row.get("mount") == "wiki"]
        self.assertEqual(len(mounted), 1)
        note = get_node(mounted[0]["id"])
        self.assertIn("Mounted read-only page", note.body)
        with self.assertRaises(VaultError):
            update_node(note.id, NodeUpdate(body="changed"))
        original = (self.mount / "Page.md").read_text(encoding="utf-8")
        self.assertIn("Mounted read-only page", original)

    def test_missing_mount_keeps_rows(self) -> None:
        add_mount("wiki", self.mount)
        shutil.rmtree(self.mount)
        status = list_mounts()[0]
        self.assertFalse(status.available)
        self.assertEqual(status.notes, 1)
        self.assertEqual(list_nodes(), [])
        report = refresh_mounts()
        self.assertGreaterEqual(report.status_changed, 1)
        status = list_mounts()[0]
        self.assertFalse(status.available)
        self.assertEqual(status.notes, 1)
        self.assertEqual(list_nodes(), [])

    def test_overlap_with_vault_is_refused(self) -> None:
        with self.assertRaises(VaultError):
            add_mount("inside", self.vault)

    def test_remove_mount(self) -> None:
        add_mount("wiki", self.mount)
        remove_mount("wiki")
        self.assertEqual(list_mounts(), [])
        create_node("Local", "still writable")
