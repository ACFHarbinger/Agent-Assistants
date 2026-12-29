"""FileVault note and attachment paths stay inside the vault root."""

from __future__ import annotations

from src.agents.plugins.knowledge import FileVault
from src.shared.errors import JobError

from support import TempHome


def _note(note_id: str, path: str, title: str = "Note") -> dict:
    return {
        "id": note_id,
        "title": title,
        "path": path,
        "body": "body",
        "supertags": [],
        "related": [],
        "might_unblock": [],
        "data_files": [],
    }


class FileVaultPathTest(TempHome):
    def setUp(self) -> None:
        super().setUp()
        self.outside = self.home / "outside"
        self.outside.mkdir()
        self.secret = self.outside / "secret.txt"
        self.secret.write_text("secret", encoding="utf-8")
        self.store = FileVault(self.home / "vault")

    def test_nested_clip_path_still_writes_inside_the_vault(self) -> None:
        note = self.store._write_note(_note("c1", "clips/hello.md", "Hello"))
        written = self.store.root / "clips" / "hello.md"
        self.assertTrue(written.is_file())
        self.assertEqual(note["path"], "clips/hello.md")

    def test_write_note_rejects_parent_segments(self) -> None:
        target = self.outside / "pwn.md"
        with self.assertRaises(JobError):
            self.store._write_note(_note("n1", "../outside/pwn.md"))
        self.assertFalse(target.exists())

    def test_write_note_rejects_an_absolute_path(self) -> None:
        target = self.outside / "abs.md"
        with self.assertRaises(JobError):
            self.store._write_note(_note("n1", str(target)))
        self.assertFalse(target.exists())

    def test_write_note_rejects_a_symlink_escape(self) -> None:
        link = self.store.root / "escape.md"
        link.symlink_to(self.secret)
        with self.assertRaises(JobError) as caught:
            self.store._write_note(_note("n1", "escape.md"))
        self.assertIn("outside", str(caught.exception))
        self.assertEqual(self.secret.read_text(encoding="utf-8"), "secret")

    def test_attach_rejects_parent_segments_in_the_name(self) -> None:
        self.store._write_note(_note("e1", "Run.md", "Run"))
        target = self.outside / "pwn.csv"
        with self.assertRaises(JobError):
            self.store.attach_data_file("e1", "../../outside/pwn.csv", "x,y\n", "csv")
        self.assertFalse(target.exists())
        self.assertEqual(self.store.get_node("e1").get("data_files"), [])

    def test_attach_rejects_an_absolute_name(self) -> None:
        self.store._write_note(_note("e1", "Run.md", "Run"))
        target = self.outside / "abs.csv"
        with self.assertRaises(JobError):
            self.store.attach_data_file("e1", str(target), "x,y\n", "csv")
        self.assertFalse(target.exists())

    def test_attach_rejects_a_symlinked_data_folder(self) -> None:
        self.store._write_note(_note("e1", "Run.md", "Run"))
        (self.store.root / "data").symlink_to(self.outside)
        with self.assertRaises(JobError) as caught:
            self.store.attach_data_file("e1", "loss.csv", "x,y\n", "csv")
        self.assertIn("outside", str(caught.exception))
        self.assertFalse((self.outside / "e1" / "loss.csv").exists())
        self.assertEqual(self.secret.read_text(encoding="utf-8"), "secret")

    def test_read_data_file_rejects_a_stored_path_that_leaves_the_vault(self) -> None:
        note = self.store._write_note(_note("e1", "Run.md", "Run"))
        note["data_files"] = [{
            "name": "secret.txt",
            "stored": "../outside/secret.txt",
            "kind": "csv",
        }]
        self.store._notes["e1"] = note
        with self.assertRaises(JobError):
            self.store.read_data_file("e1", "../outside/secret.txt")

    def test_read_data_file_rejects_a_symlink_escape(self) -> None:
        self.store._write_note(_note("e1", "Run.md", "Run"))
        stored = "data/e1/loss.csv"
        dest = self.store.root / "data" / "e1"
        dest.mkdir(parents=True)
        (dest / "loss.csv").symlink_to(self.secret)
        note = self.store.get_node("e1")
        note["data_files"] = [{"name": "loss.csv", "stored": stored, "kind": "csv"}]
        self.store._notes["e1"] = note
        with self.assertRaises(JobError) as caught:
            self.store.read_data_file("e1", stored)
        self.assertIn("outside", str(caught.exception))
        self.assertEqual(self.secret.read_text(encoding="utf-8"), "secret")

    def test_read_and_attach_still_work_for_a_plain_name(self) -> None:
        self.store._write_note(_note("e1", "Run.md", "Run"))
        self.store.attach_data_file("e1", "loss.csv", "step,loss\n1,0.5\n", "csv")
        text = self.store.read_data_file("e1", "data/e1/loss.csv")
        self.assertEqual(text, "step,loss\n1,0.5\n")
