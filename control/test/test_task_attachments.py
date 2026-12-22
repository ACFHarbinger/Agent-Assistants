"""Task attachments: copies under the data root, published with the task or not at all.

Every test runs on a throwaway data root.
"""

from __future__ import annotations

import contextlib
import hashlib
import io
import json
import os
import shutil
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch
from urllib.parse import unquote, urlsplit

from src.dashboard.api import overseer
from src.dashboard.overseer import attachments, tasks
from src.main import main
from src.shared.errors import JobError


class _Store(unittest.TestCase):
    def setUp(self) -> None:
        self._tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self._tmp.cleanup)
        self.base = Path(self._tmp.name).resolve()
        self.data = self.base / "data"
        env = patch.dict(os.environ, {"ROGUE_PLAY_DATA": str(self.data),
                                      "ROGUE_PLAY_HOT": str(self.base / "hot")})
        env.start()
        self.addCleanup(env.stop)
        self.tree = self.base / "worktree"
        self.first = self._file("set-a/frame.png", b"first frame")
        self.second = self._file("set-b/other.png", b"second frame")

    def _file(self, rel: str, content: bytes) -> Path:
        path = self.tree / rel
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(content)
        return path

    def _create(self, files, **kwargs) -> dict:
        return tasks.create("Review frames", "Two frames", created_by="tester",
                            attachments=[str(f) for f in files], **kwargs)

    def assert_nothing_published(self) -> None:
        self.assertEqual(tasks.list_tasks()["tasks"], [])
        root = attachments.root()
        if root.exists():
            self.assertEqual(sorted(p.name for p in root.iterdir() if p.name != ".staging"), [])
            staging = root / ".staging"
            self.assertEqual(list(staging.iterdir()) if staging.exists() else [], [])


class AllOrNothing(_Store):
    def test_second_copy_failing_after_the_first_was_staged(self):
        real = attachments._copy_hashed
        staged_before_failure: list[list[str]] = []

        def copy(source: Path, target: Path):
            if source == self.second:
                staged_before_failure.append(sorted(p.name for p in target.parent.iterdir()))
                target.write_bytes(b"half a fi")
                raise OSError(28, "No space left on device")
            return real(source, target)

        with patch.object(attachments, "_copy_hashed", copy), self.assertRaises(JobError) as caught:
            self._create([self.first, self.second])
        self.assertIn("attachment 2", str(caught.exception))
        self.assertIn("No space left on device", str(caught.exception))
        # The failure really came after the first file was in place.
        self.assertEqual(len(staged_before_failure), 1)
        self.assertEqual(len(staged_before_failure[0]), 1)
        self.assertTrue(staged_before_failure[0][0].startswith("01-"))
        self.assert_nothing_published()

    def test_second_copy_that_does_not_verify(self):
        real = attachments._hash_file
        calls: list[Path] = []

        def read_back(path: Path) -> str:
            calls.append(path)
            return "0" * 64 if len(calls) == 2 else real(path)

        with patch.object(attachments, "_hash_file", read_back), self.assertRaises(JobError) as caught:
            self._create([self.first, self.second])
        self.assertIn("did not verify", str(caught.exception))
        self.assertEqual(len(calls), 2)
        self.assert_nothing_published()

    def test_first_copy_changed_during_second_copy(self):
        real = attachments._copy_hashed

        def copy(source: Path, target: Path):
            result = real(source, target)
            if source == self.second:
                next(target.parent.glob("01-*")).write_bytes(b"damaged")
            return result

        with patch.object(attachments, "_copy_hashed", copy), self.assertRaisesRegex(JobError, "attachment 1"):
            self._create([self.first, self.second])
        self.assert_nothing_published()

    def test_partial_store_writes_complete_before_publication(self):
        write = os.write

        def short_write(fd, buf):
            return write(fd, buf[:17])

        with patch.object(tasks.os, "write", short_write):
            saved = self._create([self.first, self.second])
        rows = tasks.list_tasks()["tasks"]
        self.assertEqual([row["id"] for row in rows], [saved["id"]])
        self.assertEqual([Path(f["file"]).read_bytes() for f in rows[0]["attachments"]],
                         [self.first.read_bytes(), self.second.read_bytes()])

    def test_stalled_store_write_preserves_previous_task_and_files(self):
        saved = self._create([self.first])
        with patch.object(tasks.os, "write", return_value=0), self.assertRaises(JobError):
            self._create([self.second])
        self.assertEqual([row["id"] for row in tasks.list_tasks()["tasks"]], [saved["id"]])
        self.assertEqual([p.name for p in attachments.root().iterdir() if p.name != ".staging"], [saved["id"]])
        self.assertEqual(Path(saved["attachments"][0]["file"]).read_bytes(), self.first.read_bytes())

    def test_second_file_missing(self):
        with self.assertRaises(JobError):
            self._create([self.first, self.tree / "set-b" / "gone.png"])
        self.assert_nothing_published()

    def test_second_file_is_a_folder_or_a_fifo(self):
        fifo = self.tree / "pipe.png"
        os.mkfifo(fifo)
        for bad in (self.tree / "set-b", fifo):
            with self.subTest(bad=bad.name), self.assertRaises(JobError):
                self._create([self.first, bad])
            self.assert_nothing_published()

    def test_interrupt_during_the_second_copy(self):
        real = attachments._copy_hashed

        def copy(source: Path, target: Path):
            if source == self.second:
                raise KeyboardInterrupt
            return real(source, target)

        with patch.object(attachments, "_copy_hashed", copy), self.assertRaises(KeyboardInterrupt):
            self._create([self.first, self.second])
        self.assert_nothing_published()

    def test_task_row_that_cannot_be_written_takes_the_folder_back(self):
        seen: list[int] = []

        def save(path: Path, rows: list[dict]) -> None:
            seen.append(len(list((attachments.root() / rows[-1]["id"]).iterdir())))
            raise OSError(5, "Input/output error")

        with patch.object(tasks, "_save", save), self.assertRaises(JobError) as caught:
            self._create([self.first, self.second])
        self.assertIn("could not be stored", str(caught.exception))
        self.assertEqual(seen, [2])  # both files were in the task's folder when the write failed
        self.assert_nothing_published()

    def test_existing_tasks_are_untouched_by_a_failure(self):
        kept = self._create([self.first])
        before = tasks.store_path().read_bytes()
        folders = sorted(p.name for p in attachments.root().iterdir())
        with self.assertRaises(JobError):
            self._create([self.second, self.tree / "nope.png"])
        self.assertEqual(tasks.store_path().read_bytes(), before)
        self.assertEqual(sorted(p.name for p in attachments.root().iterdir()), folders)
        self.assertEqual([row["id"] for row in tasks.list_tasks()["tasks"]], [kept["id"]])

    def test_too_many_files(self):
        with patch.object(attachments, "MAX_FILES", 1), self.assertRaises(JobError):
            self._create([self.first, self.second])
        self.assert_nothing_published()


class Durable(_Store):
    def test_removing_the_source_worktree_keeps_the_copy(self):
        created = self._create([self.first, self.second])
        shutil.rmtree(self.tree)
        row = tasks.get_task(created["id"])
        self.assertEqual([a["name"] for a in row["attachments"]], ["frame.png", "other.png"])
        for record, content in zip(row["attachments"], (b"first frame", b"second frame")):
            stored = Path(record["file"])
            self.assertTrue(stored.is_relative_to(self.data / "dashboard" / "attachments" / created["id"]))
            self.assertEqual(stored.read_bytes(), content)
            self.assertEqual(record["sha256"], hashlib.sha256(content).hexdigest())
            self.assertEqual(record["size"], len(content))

    def test_stored_name_carries_the_hash_and_the_original_name(self):
        created = self._create([self.first])
        digest = hashlib.sha256(b"first frame").hexdigest()
        self.assertEqual(Path(created["attachments"][0]["file"]).name, f"01-{digest[:16]}__frame.png")

    def test_same_name_from_two_sets_stays_distinct(self):
        twin = self._file("set-b/frame.png", b"a different frame")
        same_bytes = self._file("set-c/frame.png", b"first frame")
        created = self._create([self.first, twin, same_bytes])
        files = [Path(a["file"]) for a in created["attachments"]]
        self.assertEqual(len(set(files)), 3)
        self.assertEqual([a["name"] for a in created["attachments"]], ["frame.png"] * 3)
        self.assertEqual([f.read_bytes() for f in files], [b"first frame", b"a different frame", b"first frame"])

    def test_the_row_on_disk_holds_no_machine_path(self):
        self._create([self.first])
        raw = tasks.store_path().read_text(encoding="utf-8")
        self.assertNotIn(str(self.base), raw)
        record = json.loads(raw)["tasks"][0]["attachments"][0]
        self.assertEqual(sorted(record), ["name", "path", "sha256", "size"])
        self.assertTrue(record["path"].startswith("dashboard/attachments/"))

    def test_the_data_root_can_move(self):
        created = self._create([self.first])
        moved = self.base / "moved data"
        self.data.rename(moved)
        with patch.dict(os.environ, {"ROGUE_PLAY_DATA": str(moved)}):
            stored = Path(tasks.get_task(created["id"])["attachments"][0]["file"])
            self.assertTrue(stored.is_relative_to(moved))
            self.assertEqual(stored.read_bytes(), b"first frame")

    def test_every_read_resolves_the_file(self):
        created = self._create([self.first])
        ident = created["id"]
        rows = [created, tasks.get_task(ident), tasks.list_tasks()["tasks"][0],
                tasks.update(ident, read=True), tasks.mark_all_read()["tasks"][0]]
        self.assertEqual(len({row["attachments"][0]["file"] for row in rows}), 1)

    def test_a_record_that_points_outside_the_store_gets_no_file(self):
        for path in ("../../etc/passwd", "dashboard/attachments/../../secret", "/etc/passwd",
                     "dashboard/attachments/abc/../..", "elsewhere/attachments/abc/x.png"):
            with self.subTest(path=path):
                row = attachments.present({"id": "x", "attachments": [{"name": "x", "path": path}]})
                self.assertNotIn("file", row["attachments"][0])

    def test_a_task_without_attachments_has_the_old_shape(self):
        created = tasks.create("Plain", "No files", created_by="tester")
        self.assertNotIn("attachments", created)
        self.assertFalse(attachments.root().exists())


class NoteImages(_Store):
    def _note(self, markdown: str) -> dict:
        return self._create([self.first, self.second], markdown=markdown, markdown_base=self.tree)

    @staticmethod
    def _targets(markdown: str) -> list[Path]:
        return [Path(unquote(urlsplit(part.split(")")[0]).path)) for part in markdown.split("](")[1:]
                if part.startswith("file://")]

    def test_relative_absolute_and_file_url_references_follow_the_copy(self):
        created = self._note(f"![a](set-a/frame.png)\n\n![b]({self.second})\n\n![c]({self.first.as_uri()})\n")
        shutil.rmtree(self.tree)
        shown = tasks.get_task(created["id"])["doc"]["markdown"]
        stored = [Path(a["file"]) for a in created["attachments"]]
        self.assertEqual(self._targets(shown), [stored[0], stored[1], stored[0]])

    def test_the_stored_note_holds_positions(self):
        self._note("![a](set-a/frame.png)\n![b](<set-b/other.png>)\n")
        raw = json.loads(tasks.store_path().read_text(encoding="utf-8"))["tasks"][0]["doc"]["markdown"]
        self.assertEqual(raw, "![a](attachment:1)\n![b](attachment:2)\n")

    def test_a_reference_to_a_file_that_was_not_attached_is_left_alone(self):
        self._file("set-a/unattached.png", b"x")
        created = self._note("![x](set-a/unattached.png) and ![y](attachment:9) and [text](set-a/frame.png)\n")
        self.assertEqual(tasks.get_task(created["id"])["doc"]["markdown"],
                         "![x](set-a/unattached.png) and ![y](attachment:9) and [text](set-a/frame.png)\n")

    def test_a_data_root_with_spaces_and_parentheses_gives_a_usable_url(self):
        odd = self.base / "review data (copy)"
        with patch.dict(os.environ, {"ROGUE_PLAY_DATA": str(odd)}):
            created = self._note("![a](set-a/frame.png)\n")
            shown = created["doc"]["markdown"]
            self.assertNotIn(" (copy", shown)
            self.assertEqual(self._targets(shown)[0].read_bytes(), b"first frame")

    def test_answers_still_save_on_a_note_with_attachments(self):
        created = self._note('![a](set-a/frame.png)\n\n```ask\n{"id":"ok","type":"yesno","prompt":"Keep?"}\n```\n')
        answered = tasks.save_answers(created["id"], {"ok": "yes"}, submit=True)
        self.assertEqual(answered["status"], "done")
        self.assertIn("file://", answered["doc"]["markdown"])


class Cli(_Store):
    def _run(self, *extra: str) -> tuple[int, str]:
        out, err = io.StringIO(), io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            code = main(["task", "add", "--title", "Frames", "--description", "Look", "--by", "tester", *extra])
        return code, out.getvalue() + err.getvalue()

    def test_attach_twice(self):
        code, output = self._run("--attach", str(self.first), "--attach", str(self.second))
        self.assertEqual(code, 0, output)
        row = tasks.list_tasks()["tasks"][0]
        self.assertEqual([a["name"] for a in row["attachments"]], ["frame.png", "other.png"])

    def test_bad_second_attach_fails_the_command_and_publishes_nothing(self):
        code, output = self._run("--attach", str(self.first), "--attach", str(self.tree / "gone.png"))
        self.assertNotEqual(code, 0)
        self.assertIn("attachment 2", output)
        self.assertNotIn("Traceback", output)
        self.assert_nothing_published()

    def test_note_image_relative_to_the_note_file(self):
        note = self.tree / "note.md"
        note.write_text("![a](set-a/frame.png)\n", encoding="utf-8")
        code, output = self._run("--markdown-file", str(note), "--attach", str(self.first))
        self.assertEqual(code, 0, output)
        shutil.rmtree(self.tree)
        markdown = tasks.list_tasks()["tasks"][0]["doc"]["markdown"]
        self.assertIn(self.data.as_uri() + "/dashboard/attachments/", markdown)


class Http(_Store):
    def test_post_tasks_does_not_copy_files_named_by_a_client(self):
        body = {"title": "Remote", "description": "Names a server file", "created_by": "client",
                "attachments": [str(self.first)]}
        created = overseer.create_task(SimpleNamespace(body=body))
        self.assertNotIn("attachments", created)
        self.assertFalse(attachments.root().exists())


if __name__ == "__main__":
    unittest.main()
