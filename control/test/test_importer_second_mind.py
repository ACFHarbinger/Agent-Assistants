"""Second-Mind vault folder and JSON fixture import. Bodies land as Markdown."""

from __future__ import annotations

import tempfile
from pathlib import Path

from src.agents import knowledge
from src.agents.vault import get_node, list_nodes, set_vault_root
from src.agents.vault.errors import VaultError
from src.agents.vault.importer import import_db, import_json, import_source, import_vault_folder

from support import TempHome

FIXTURES = Path(__file__).resolve().parent / "fixtures" / "second_mind"


class ImporterTest(TempHome):
    def setUp(self) -> None:
        super().setUp()
        knowledge.reset()
        self.vault = Path(tempfile.mkdtemp(prefix="ca-vault-", dir=self.home))
        set_vault_root(self.vault)

    def test_vault_folder_copies_markdown_bodies(self) -> None:
        report = import_vault_folder(FIXTURES / "vault")
        self.assertEqual(report["copied"], 1)
        target = self.vault / "Lemma.md"
        self.assertTrue(target.is_file())
        raw = target.read_text(encoding="utf-8")
        self.assertIn("A short imported lemma", raw)
        listed = list_nodes()
        self.assertEqual(len(listed), 1)
        note = get_node(listed[0]["id"])
        self.assertIn("A short imported lemma", note.body)
        self.assertEqual(
            note.body.strip().splitlines()[0], "A short imported lemma. See [[Daily]]."
        )

    def test_json_fixture_writes_disk_bodies(self) -> None:
        report = import_json(FIXTURES / "export.json")
        self.assertEqual(report["written"], 1)
        path = self.vault / "imported-card.md"
        self.assertTrue(path.is_file())
        self.assertIn("Body stored on disk after import.", path.read_text(encoding="utf-8"))
        listed = list_nodes()[0]
        self.assertEqual(listed["title"], "Imported card")
        note = get_node(listed["id"])
        self.assertEqual(note.body.strip(), "Body stored on disk after import.")

    def test_import_source_detects_folder_and_json(self) -> None:
        folder = import_source(FIXTURES / "vault")
        self.assertEqual(folder["kind"], "vault")
        knowledge.reset()
        set_vault_root(self.vault)
        payload = import_source(FIXTURES / "export.json")
        self.assertEqual(payload["kind"], "json")

    def test_db_fixture_uses_sidecar_when_worker_cannot_open_db(self) -> None:
        db = self.home / "store.db"
        db.write_bytes(b"fixture-not-a-live-second-mind-db")
        sidecar = Path(str(db) + ".json")
        sidecar.write_text(
            (FIXTURES / "store.db.json").read_text(encoding="utf-8"), encoding="utf-8"
        )
        report = import_db(db)
        self.assertEqual(report["kind"], "db")
        self.assertGreaterEqual(report["written"], 1)
        written = self.vault / "db-lemma.md"
        self.assertTrue(written.is_file())
        self.assertIn("Body from the fixture db.", written.read_text(encoding="utf-8"))
        note = get_node(list_nodes()[0]["id"])
        self.assertEqual(note.body.strip(), "Body from the fixture db.")

    def test_json_path_escape_is_refused(self) -> None:
        payload = self.home / "escape.json"
        payload.write_text(
            '{"notes":[{"title":"Escape","path":"../escaped.md","body":"nope"}]}',
            encoding="utf-8",
        )
        with self.assertRaises(VaultError):
            import_json(payload)
        self.assertFalse((self.home / "escaped.md").exists())

    def test_folder_import_refuses_a_symlink_destination(self) -> None:
        outside = self.home / "outside.md"
        outside.write_text("keep\n", encoding="utf-8")
        (self.vault / "Lemma.md").symlink_to(outside)
        with self.assertRaises(VaultError):
            import_vault_folder(FIXTURES / "vault")
        self.assertEqual(outside.read_text(encoding="utf-8"), "keep\n")

    def test_copy_false_adopts_the_given_folder(self) -> None:
        report = import_source(FIXTURES / "obsidian", copy=False)
        self.assertEqual(report["kind"], "vault")
        self.assertEqual(report["copied"], 0)
        paths = {row["path"] for row in list_nodes()}
        self.assertEqual(paths, {"Daily.md", "Lemma.md"})

    def test_obsidian_folder_import_indexes_foreign_markdown(self) -> None:
        report = import_vault_folder(FIXTURES / "obsidian")
        self.assertEqual(report["copied"], 2)
        paths = {row["path"] for row in list_nodes()}
        self.assertEqual(paths, {"Daily.md", "Lemma.md"})
